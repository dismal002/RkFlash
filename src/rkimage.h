#ifndef RKIMAGE_H
#define RKIMAGE_H

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

// One entry in the RKBOOT loader block (inside an RKFW image or a .bin loader).
struct RkBootEntry {
    int type;           // 1 = 0x471 (DDR init), 2 = 0x472 (USB plug), 4 = loader data
    QString name;       // e.g. "DDR", "USB", "FlashHead", "FlashData", "FlashBoot"
    quint32 offset;     // offset of the data inside the RKBOOT block
    quint32 size;
    quint32 delay;
};

// One partition in the RKAF firmware archive.
struct RkPartition {
    QString name;
    QString file;
    quint32 flashSize;
    quint32 fileOffset; // byte offset from the start of the RKAF archive
    quint32 flashAddr;  // start LBA on the device flash
    quint32 paddedSize;
    quint32 size;
};

// Parser for Rockchip firmware files: update.img (RKFW), .img (RKAF) and
// loader .bin (RKBOOT).
class RkImage {
public:
    RkImage();

    bool load(const QString &path, QString *err = 0);

    QString path;
    QString firmwareVersion; // shown as "1.0.00"
    QString loaderVersion;   // shown as "1.01"
    QString chip;            // shown as "RK3568"
    QString model;

    bool hasBoot;            // RKBOOT loader block is present
    bool rc4Loader;          // RKBOOT entries are RC4 coded
    bool hasFirmware;        // RKAF archive is present

    quint32 rkafOffset;
    quint32 rkafSize;

    QVector<RkBootEntry> entries471;
    QVector<RkBootEntry> entries472;
    QVector<RkBootEntry> loaderEntries;
    QVector<RkPartition> partitions;

    // Raw (or RC4 decoded) data of a boot entry.
    QByteArray bootEntryData(const RkBootEntry &e, bool decodeRc4) const;
    // Data of the RKBOOT block itself.
    QByteArray bootBlock() const { return m_boot; }

    // Data of one RKAF partition. Returns false on read error.
    bool partitionData(int index, QByteArray *out) const;
    bool partitionDataRange(int index, quint64 offset, quint64 len, QByteArray *out) const;
    // Reads the parameter partition and returns partition name -> LBA map.
    QHash<QString, quint32> parameterMap() const;

    // Builds the new-format ID block (FlashHead + FlashData + FlashBoot).
    bool buildIdb(QByteArray *out, QString *err) const;

    static QString chipName(quint32 code);
    static QString formatFwVersion(quint32 v);
    static QString formatLoaderVersion(quint32 v);
    static void rc4(QByteArray &data);

private:
    bool parseBoot();
    bool parseRkaf(quint32 off, quint32 size, QString *err);

    QByteArray m_boot;
    quint32 m_fwVersion;
};

#endif
