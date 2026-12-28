#include "rkimage.h"

#include <QFile>
#include <QHash>

#include <cstring>

namespace {

quint32 rd32(const QByteArray &b, int o)
{
    return quint32(quint8(b.at(o))) |
           (quint32(quint8(b.at(o + 1))) << 8) |
           (quint32(quint8(b.at(o + 2))) << 16) |
           (quint32(quint8(b.at(o + 3))) << 24);
}

QString fixedString(const QByteArray &b, int o, int n)
{
    int len = 0;
    while (len < n && b.at(o + len) != '\0')
        ++len;
    return QString::fromLocal8Bit(b.constData() + o, len).trimmed();
}

quint32 align2048(quint32 v)
{
    return (v + 2047u) & ~2047u;
}

void rc4Block(unsigned char *buf, int len)
{
    static const unsigned char key[16] = {
        124, 78, 3, 4, 85, 5, 9, 7, 45, 44, 123, 56, 23, 13, 23, 17
    };
    unsigned char S[256], K[256], temp;
    unsigned short i, j, t, x;

    j = 0;
    for (i = 0; i < 256; ++i) {
        S[i] = (unsigned char)i;
        j &= 0x0f;
        K[i] = key[j];
        ++j;
    }
    j = 0;
    for (i = 0; i < 256; ++i) {
        j = (unsigned short)((j + S[i] + K[i]) % 256);
        temp = S[i];
        S[i] = S[j];
        S[j] = temp;
    }
    i = j = 0;
    for (x = 0; x < len; ++x) {
        i = (unsigned short)((i + 1) % 256);
        j = (unsigned short)((j + S[i]) % 256);
        temp = S[i];
        S[i] = S[j];
        S[j] = temp;
        t = (unsigned short)((S[i] + (S[j] % 256)) % 256);
        buf[x] ^= S[t];
    }
}

} // namespace

RkImage::RkImage()
    : hasBoot(false), rc4Loader(false), hasFirmware(false),
      rkafOffset(0), rkafSize(0), m_fwVersion(0)
{
}

QString RkImage::formatFwVersion(quint32 v)
{
    quint32 major = (v >> 24) & 0xff;
    quint32 minor = (v >> 16) & 0xff;
    quint32 rev = v & 0xffff;
    return QString("%1.%2.%3")
        .arg(major)
        .arg(minor)
        .arg(rev, 2, 10, QChar('0'));
}

QString RkImage::formatLoaderVersion(quint32 v)
{
    quint32 major = (v >> 24) & 0xff;
    quint32 minor = (v >> 16) & 0xff;
    return QString("%1.%2")
        .arg(major)
        .arg(minor, 2, 10, QChar('0'));
}

QString RkImage::chipName(quint32 code)
{
    if (code == 0)
        return QString();
    char c[4] = {
        char(code & 0xff), char((code >> 8) & 0xff),
        char((code >> 16) & 0xff), char((code >> 24) & 0xff)
    };
    bool digits = true, digitsRev = true;
    for (int i = 0; i < 4; ++i) {
        if (c[i] < '0' || c[i] > '9')
            digits = false;
        if (c[3 - i] < '0' || c[3 - i] > '9')
            digitsRev = false;
    }
    if (digits)
        return QString("RK") + QLatin1String(c, 4);
    if (digitsRev) {
        char r[4] = { c[3], c[2], c[1], c[0] };
        return QString("RK") + QLatin1String(r, 4);
    }
    switch (code) {
    case 0x10: return "RK27";
    case 0x11: return "RKCAYMAN";
    case 0x20: case 1: return "RK28";
    case 0x21: case 2: return "RK281X";
    case 0x22: case 3: return "RKPANDA";
    case 0x30: case 5: return "RKNANO";
    case 0x31: case 6: return "RKSMART";
    case 0x40: case 7: return "RKCROWN";
    case 0x50: case 8: return "RK29";
    case 0x51: case 9: return "RK292X";
    case 0x60: case 10: return "RK30";
    case 0x61: case 11: return "RK30B";
    case 0x70: case 12: return "RK31";
    case 0x80: case 13: return "RK32";
    default: break;
    }
    return QString("RK%1").arg(code, 0, 16).toUpper();
}

bool RkImage::load(const QString &filePath, QString *err)
{
    *this = RkImage();
    path = filePath;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err)
            *err = "Cannot open file.";
        return false;
    }
    QByteArray head = f.read(1024);
    if (head.size() < 4) {
        if (err)
            *err = "File is too small.";
        return false;
    }

    bool loaderOnly = path.toLower().endsWith(".bin");
    quint32 bootOffset = 0, bootSize = 0;
    quint32 chipCode = 0;

    if (head.startsWith("RKFW")) {
        if (head.size() < 0x66) {
            if (err)
                *err = "Invalid RKFW header.";
            return false;
        }
        m_fwVersion = rd32(head, 0x06);
        firmwareVersion = formatFwVersion(m_fwVersion);
        chipCode = rd32(head, 0x15);
        bootOffset = rd32(head, 0x19);
        bootSize = rd32(head, 0x1D);
        rkafOffset = rd32(head, 0x21);
        rkafSize = rd32(head, 0x25);
        loaderOnly = false;
    } else if (head.startsWith("RKAF")) {
        chipCode = 0;
        rkafOffset = 0;
        rkafSize = quint32(f.size());
        if (rkafSize > 0xffffffffu)
            rkafSize = 0xffffffffu;
        loaderOnly = false;
    } else if (head.startsWith("BOOT")) {
        // Raw loader (.bin): the whole file is an RKBOOT block.
        bootOffset = 0;
        bootSize = quint32(f.size());
        loaderOnly = true;
    } else {
        if (err)
            *err = "Unknown firmware format.";
        return false;
    }

    if (bootSize > 0) {
        if (quint64(bootOffset) + bootSize > quint64(f.size())) {
            if (err)
                *err = "Loader block is outside the file.";
            return false;
        }
        f.seek(bootOffset);
        m_boot = f.read(bootSize);
        if (!parseBoot()) {
            if (err)
                *err = "Invalid loader block (RKBOOT).";
            return false;
        }
    }

    if (loaderOnly) {
        firmwareVersion = "1.0.00";
        if (hasBoot)
            chipCode = rd32(m_boot, 0x15);
    }

    if (!hasFirmware) {
        if (rkafOffset > 0 || head.startsWith("RKAF")) {
            QString e;
            if (!parseRkaf(head.startsWith("RKAF") ? 0 : rkafOffset,
                           head.startsWith("RKAF") ? quint32(f.size()) : rkafSize, &e)) {
                if (err)
                    *err = e;
                return false;
            }
        }
    }

    if (chipCode == 0 && hasBoot)
        chipCode = rd32(m_boot, 0x15);
    chip = chipName(chipCode);
    if (chip.isEmpty())
        chip = "Unknown";
    if (firmwareVersion.isEmpty())
        firmwareVersion = formatFwVersion(m_fwVersion);

    return hasBoot || hasFirmware;
}

bool RkImage::parseBoot()
{
    if (m_boot.size() < 0x66)
        return false;
    if (!m_boot.startsWith("BOOT") && !m_boot.startsWith("LDR "))
        return false;

    quint32 version = rd32(m_boot, 0x06);
    loaderVersion = formatLoaderVersion(version);
    rc4Loader = (quint8(m_boot.at(0x2c)) != 0);
    hasBoot = true;

    struct Group { int count; quint32 offset; int esize; };
    Group groups[3] = {
        { quint8(m_boot.at(0x19)), rd32(m_boot, 0x1a), quint8(m_boot.at(0x1e)) },
        { quint8(m_boot.at(0x1f)), rd32(m_boot, 0x20), quint8(m_boot.at(0x24)) },
        { quint8(m_boot.at(0x25)), rd32(m_boot, 0x26), quint8(m_boot.at(0x2a)) }
    };
    QVector<RkBootEntry> *lists[3] = { &entries471, &entries472, &loaderEntries };

    for (int g = 0; g < 3; ++g) {
        // Entry layout (packed, 57 bytes): u8 size, u32 type, 20 x u16 name,
        // u32 dataOffset, u32 dataSize, u32 dataDelay.
        if (groups[g].esize < 57)
            continue;
        for (int i = 0; i < groups[g].count; ++i) {
            int o = int(groups[g].offset) + i * groups[g].esize;
            if (o < 0 || o + 57 > m_boot.size())
                break;
            RkBootEntry e;
            e.type = int(rd32(m_boot, o + 1));
            QString name;
            for (int k = 0; k < 20; ++k) {
                char ch = char(quint8(m_boot.at(o + 5 + k * 2)));
                if (ch)
                    name.append(QChar(ch));
            }
            e.name = name;
            e.offset = rd32(m_boot, o + 45);
            e.size = rd32(m_boot, o + 49);
            e.delay = rd32(m_boot, o + 53);
            if (quint64(e.offset) + e.size <= quint64(m_boot.size()))
                lists[g]->append(e);
        }
    }
    return true;
}

bool RkImage::parseRkaf(quint32 off, quint32 size, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err)
            *err = "Cannot open firmware file.";
        return false;
    }
    if (!f.seek(off))
        return false;
    QByteArray head = f.read(0x8c);
    if (head.size() < 0x8c || !head.startsWith("RKAF")) {
        if (err)
            *err = "Invalid RKAF archive.";
        return false;
    }
    quint32 num = rd32(head, 0x88);
    if (num > 64)
        num = 64;
    model = fixedString(head, 0x08, 0x22);

    QByteArray table = f.read(int(num) * 112);
    if (table.size() < int(num) * 112) {
        if (err)
            *err = "Truncated partition table.";
        return false;
    }
    for (quint32 i = 0; i < num; ++i) {
        const QByteArray e = table.mid(int(i) * 112, 112);
        RkPartition p;
        p.name = fixedString(e, 0, 32);
        p.file = fixedString(e, 32, 60);
        p.flashSize = rd32(e, 92);
        p.fileOffset = rd32(e, 96);
        p.flashAddr = rd32(e, 100);
        p.paddedSize = rd32(e, 104);
        p.size = rd32(e, 108);
        partitions.append(p);
    }
    hasFirmware = true;
    rkafOffset = off;
    rkafSize = size;
    return true;
}

QByteArray RkImage::bootEntryData(const RkBootEntry &e, bool decodeRc4) const
{
    if (e.offset > quint32(m_boot.size()) || e.size > quint32(m_boot.size()) - e.offset)
        return QByteArray();
    QByteArray data = m_boot.mid(int(e.offset), int(e.size));
    if (decodeRc4 && rc4Loader) {
        for (int i = 0; i + 512 <= data.size(); i += 512)
            rc4Block(reinterpret_cast<unsigned char *>(data.data()) + i, 512);
    }
    return data;
}

void RkImage::rc4(QByteArray &data)
{
    for (int i = 0; i + 512 <= data.size(); i += 512)
        rc4Block(reinterpret_cast<unsigned char *>(data.data()) + i, 512);
}

bool RkImage::partitionDataRange(int index, quint64 offset, quint64 len, QByteArray *out) const
{
    if (index < 0 || index >= partitions.size())
        return false;
    const RkPartition &p = partitions.at(index);
    if (offset + len > p.size)
        len = (offset < p.size) ? (p.size - offset) : 0;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    quint64 abs = quint64(rkafOffset) + p.fileOffset + offset;
    if (!f.seek(abs))
        return false;
    *out = f.read(int(len));
    return quint32(out->size()) == len;
}

bool RkImage::partitionData(int index, QByteArray *out) const
{
    if (index < 0 || index >= partitions.size())
        return false;
    return partitionDataRange(index, 0, partitions.at(index).size, out);
}

QHash<QString, quint32> RkImage::parameterMap() const
{
    QHash<QString, quint32> map;
    for (int i = 0; i < partitions.size(); ++i) {
        if (partitions.at(i).name != "parameter")
            continue;
        QByteArray data;
        if (!partitionData(i, &data))
            break;
        int start = 0;
        if (data.startsWith("PARM"))
            start = 8;
        QString text = QString::fromLatin1(data.mid(start));
        int idx = text.indexOf("mtdparts=");
        if (idx < 0)
            break;
        QString rest = text.mid(idx + 9);
        int colon = rest.indexOf(':');
        if (colon < 0)
            break;
        rest = rest.mid(colon + 1);
        rest = rest.section('\n', 0, 0);
        rest = rest.section(';', 0, 0);
        const QStringList parts = rest.split(',');
        for (int k = 0; k < parts.size(); ++k) {
            QString tok = parts.at(k).trimmed();
            int lp = tok.indexOf('(');
            int rp = tok.indexOf(')');
            if (lp < 0 || rp < lp)
                continue;
            QString name = tok.mid(lp + 1, rp - lp - 1);
            name = name.section(':', 0, 0);
            QString addrPart = tok.left(lp);
            int at = addrPart.indexOf('@');
            if (at < 0)
                continue;
            bool ok = false;
            quint32 lba = addrPart.mid(at + 1).toUInt(&ok, 16);
            if (ok)
                map.insert(name, lba);
        }
        break;
    }
    return map;
}

bool RkImage::buildIdb(QByteArray *out, QString *err) const
{
    const RkBootEntry *head = 0, *data = 0, *boot = 0;
    for (int i = 0; i < loaderEntries.size(); ++i) {
        const RkBootEntry &e = loaderEntries.at(i);
        if (e.name.compare("FlashHead", Qt::CaseInsensitive) == 0)
            head = &loaderEntries.at(i);
        else if (e.name.compare("FlashData", Qt::CaseInsensitive) == 0)
            data = &loaderEntries.at(i);
        else if (e.name.compare("FlashBoot", Qt::CaseInsensitive) == 0)
            boot = &loaderEntries.at(i);
    }
    if (!data || !boot) {
        if (err)
            *err = "Loader block has no FlashData/FlashBoot entry.";
        return false;
    }
    if (!head) {
        if (err)
            *err = "This old loader format is not supported by this tool.";
        return false;
    }

    QByteArray h = bootEntryData(*head, true);
    QByteArray d = bootEntryData(*data, true);
    QByteArray b = bootEntryData(*boot, true);
    if (h.isEmpty() || d.isEmpty() || b.isEmpty()) {
        if (err)
            *err = "Loader entries are empty.";
        return false;
    }

    quint32 headSec = align2048(quint32(h.size())) / 512;
    quint32 dataSec = align2048(quint32(d.size())) / 512;
    quint32 bootSec = align2048(quint32(b.size())) / 512;
    quint32 total = headSec + dataSec + bootSec;

    QByteArray idb;
    idb.reserve(int(total) * 512);
    idb.fill('\0', int(total) * 512);
    std::memcpy(idb.data(), h.constData(), h.size());
    std::memcpy(idb.data() + headSec * 512, d.constData(), d.size());
    std::memcpy(idb.data() + (headSec + dataSec) * 512, b.constData(), b.size());
    *out = idb;
    return true;
}
