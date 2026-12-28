#ifndef RKUSB_H
#define RKUSB_H

#include <QByteArray>
#include <QList>
#include <QString>

// A Rockchip USB device found in sysfs.
struct UsbDevice {
    int bus;
    int devnum;
    quint16 vid;
    quint16 pid;
    quint16 bcdUsb;
    QString sysName;    // sysfs entry name, e.g. "1-2"
    QString devPath;    // USB port path, e.g. "2"
    QString product;
    QString usbType;    // "Maskrom" or "Loader"
    QString chip;       // best guess from the product ID
    int port;           // root port number (1..)

    QString key() const;      // stable key of the physical port
    QString usbFsPath() const;
};

namespace UsbScanner {
QList<UsbDevice> scanRockusb();
UsbDevice findLoaderOnPort(int bus, const QString &devPath);
QString chipFromPid(quint16 pid);
}

// Rockchip "rockusb" protocol over Linux usbfs (no libusb needed).
class Rockusb {
public:
    Rockusb();
    ~Rockusb();

    bool open(const UsbDevice &dev, QString *err);
    void close();
    bool isOpen() const { return m_fd >= 0; }
    UsbDevice device() const { return m_dev; }

    bool testUnitReady(int *status = 0);
    bool readChipInfo(QByteArray *out);
    bool readFlashId(QByteArray *out);
    bool readFlashInfo(QByteArray *out);
    bool readCapability(QByteArray *out);
    bool readLba(quint32 pos, quint16 count, QByteArray *out);
    bool writeLba(quint32 pos, quint16 count, const QByteArray &data);
    bool eraseLba(quint32 pos, quint16 count);
    bool resetDevice(quint8 subcode = 0);
    // Vendor request used in Maskrom mode: 0x0471 (DDR) and 0x0472 (USB plug).
    bool deviceRequest(quint16 request, const QByteArray &data);
    QString lastError() const { return m_err; }

private:
    bool sendCbw(quint8 code, quint8 flags, quint8 cbwLen, quint32 transferLen,
                 quint8 reserved, quint32 address, quint16 length, quint32 *tag);
    bool readCsw(quint32 tag, quint8 *status, quint32 *residue = 0);
    bool bulkOut(const char *data, int len);
    bool bulkIn(char *data, int len);
    bool controlOut(quint8 request, quint16 value, quint16 index, const char *data, int len);

    int m_fd;
    int m_iface;
    unsigned char m_epIn;
    unsigned char m_epOut;
    UsbDevice m_dev;
    quint32 m_tag;
    QString m_err;
};

#endif
