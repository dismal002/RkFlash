#include "rkusb.h"

#include <QDir>
#include <QFile>
#include <QHash>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

quint16 le16(const QByteArray &b, int o)
{
    return quint16(quint8(b.at(o))) | (quint16(quint8(b.at(o + 1))) << 8);
}

quint32 le32(const QByteArray &b, int o)
{
    return quint32(quint8(b.at(o))) |
           (quint32(quint8(b.at(o + 1))) << 8) |
           (quint32(quint8(b.at(o + 2))) << 16) |
           (quint32(quint8(b.at(o + 3))) << 24);
}

void put16(QByteArray &b, int o, quint16 v)
{
    b[o] = char(v & 0xff);
    b[o + 1] = char((v >> 8) & 0xff);
}

void put32(QByteArray &b, int o, quint32 v)
{
    b[o] = char(v & 0xff);
    b[o + 1] = char((v >> 8) & 0xff);
    b[o + 2] = char((v >> 16) & 0xff);
    b[o + 3] = char((v >> 24) & 0xff);
}

QString readSys(const QString &dir, const QString &file)
{
    QFile f(dir + "/" + file);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromLocal8Bit(f.readAll()).trimmed();
}

quint16 crc16Ccitt(const QByteArray &data)
{
    const unsigned char poly = 0x80; // used as a bit mask below
    Q_UNUSED(poly);
    quint16 crc = 0xffff;
    for (int k = 0; k < data.size(); ++k) {
        unsigned char ch = static_cast<unsigned char>(data.at(k));
        for (unsigned int i = 0x80; i != 0; i >>= 1) {
            if ((crc & 0x8000) != 0) {
                crc = quint16(crc << 1);
                crc ^= 0x1021;
            } else {
                crc = quint16(crc << 1);
            }
            if ((ch & i) != 0)
                crc ^= 0x1021;
        }
    }
    return crc;
}

bool parseDescriptors(const QByteArray &d, int *iface, unsigned char *epIn, unsigned char *epOut)
{
    if (d.size() < 18)
        return false;
    int off = int(quint8(d.at(0)));
    bool foundAny = false, foundRock = false;

    while (off + 2 <= d.size()) {
        int len = int(quint8(d.at(off)));
        int type = int(quint8(d.at(off + 1)));
        if (len < 2 || off + len > d.size())
            break;
        if (type == 4 && len >= 9) {
            int cls = int(quint8(d.at(off + 5)));
            int sub = int(quint8(d.at(off + 6)));
            int proto = int(quint8(d.at(off + 7)));
            int num = int(quint8(d.at(off + 2)));
            unsigned char in = 0, out = 0;
            int p = off + len;
            while (p + 2 <= d.size()) {
                int elen = int(quint8(d.at(p)));
                int etype = int(quint8(d.at(p + 1)));
                if (elen < 2 || p + elen > d.size())
                    break;
                if (etype == 4)
                    break;
                if (etype == 5 && elen >= 7) {
                    unsigned char addr = (unsigned char)quint8(d.at(p + 2));
                    int attr = int(quint8(d.at(p + 3))) & 0x03;
                    if (attr == 2) {
                        if (addr & 0x80) {
                            if (!in) in = addr;
                        } else {
                            if (!out) out = addr;
                        }
                    }
                }
                p += elen;
            }
            if (in && out) {
                bool rock = (cls == 0xff && sub == 6 && proto == 5);
                if (rock || !foundAny) {
                    if (!foundRock) {
                        *iface = num;
                        *epIn = in;
                        *epOut = out;
                        foundAny = true;
                    }
                    if (rock) {
                        foundRock = true;
                        *iface = num;
                        *epIn = in;
                        *epOut = out;
                    }
                }
            }
        }
        off += len;
    }
    return foundAny;
}

} // namespace

QString UsbDevice::key() const
{
    return QString("%1:%2").arg(bus).arg(devPath);
}

QString UsbDevice::usbFsPath() const
{
    return QString("/dev/bus/usb/%1/%2")
        .arg(bus, 3, 10, QChar('0'))
        .arg(devnum, 3, 10, QChar('0'));
}

QString UsbScanner::chipFromPid(quint16 pid)
{
    switch (pid & 0xff00) {
    case 0x2800: return "RK2818";
    case 0x2900: return "RK2918";
    case 0x3000: return "RK3066";
    case 0x3100: return "RK3188";
    case 0x3200: return "RK3288";
    case 0x3300: return "RK3399";
    case 0x3500: return "RK3568";
    default: break;
    }
    switch (pid) {
    case 0x292c: return "RK3026";
    case 0x301a: return "RK3036";
    case 0x310c: return "RK312X";
    case 0x310d: return "RK3126";
    case 0x320b: return "RK322X";
    case 0x320c: return "RK3328";
    case 0x330e: return "RK3308";
    case 0x350b: return "RK3588";
    case 0x350c: return "RK3528";
    default: break;
    }
    return "RK3568";
}

QList<UsbDevice> UsbScanner::scanRockusb()
{
    QList<UsbDevice> list;
    QDir dir("/sys/bus/usb/devices");
    const QStringList names = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (int i = 0; i < names.size(); ++i) {
        const QString name = names.at(i);
        if (name.contains(':'))
            continue;
        const QString base = dir.filePath(name);
        if (!QFile::exists(base + "/idVendor"))
            continue;

        bool okV = false, okP = false;
        quint16 vid = readSys(base, "idVendor").toUShort(&okV, 16);
        quint16 pid = readSys(base, "idProduct").toUShort(&okP, 16);
        if (!okV || !okP)
            continue;
        if (vid != 0x2207)
            continue;
        // Lower PID range is MSC (mass storage), not Rockusb.
        if ((pid >> 8) == 0)
            continue;

        QFile df(base + "/descriptors");
        quint16 bcdUsb = 0x0200;
        if (df.open(QIODevice::ReadOnly)) {
            QByteArray d = df.read(18);
            if (d.size() >= 4)
                bcdUsb = le16(d, 2);
        }

        UsbDevice dev;
        dev.vid = vid;
        dev.pid = pid;
        dev.bcdUsb = bcdUsb;
        dev.sysName = name;
        dev.bus = readSys(base, "busnum").toInt();
        dev.devnum = readSys(base, "devnum").toInt();
        dev.devPath = readSys(base, "devpath");
        if (dev.devPath.isEmpty())
            dev.devPath = "1";
        dev.product = readSys(base, "product");
        if (dev.product.isEmpty())
            dev.product = chipFromPid(pid);
        // Rockusb convention: bcdUSB bit 0 = 1 means Loader, 0 means Maskrom.
        dev.usbType = (bcdUsb & 0x0001) ? "Loader" : "Maskrom";
        dev.chip = chipFromPid(pid);
        QString first = dev.devPath.section('.', 0, 0);
        dev.port = first.toInt();
        if (dev.port <= 0)
            dev.port = 1;
        list.append(dev);
    }
    return list;
}

UsbDevice UsbScanner::findLoaderOnPort(int bus, const QString &devPath)
{
    QList<UsbDevice> list = scanRockusb();
    for (int i = 0; i < list.size(); ++i) {
        const UsbDevice &d = list.at(i);
        if (d.bus == bus && d.devPath == devPath && d.usbType == "Loader")
            return d;
    }
    return UsbDevice();
}

// ---------------------------------------------------------------------------

Rockusb::Rockusb()
    : m_fd(-1), m_iface(0), m_epIn(0), m_epOut(0), m_tag(0x12345678)
{
}

Rockusb::~Rockusb()
{
    close();
}

bool Rockusb::open(const UsbDevice &dev, QString *err)
{
    close();
    m_dev = dev;
    m_err.clear();

    m_fd = ::open(dev.usbFsPath().toLocal8Bit().constData(), O_RDWR);
    if (m_fd < 0) {
        m_err = QString("Cannot open %1: %2").arg(dev.usbFsPath(), QString::fromLocal8Bit(strerror(errno)));
        if (errno == EACCES)
            m_err += " (run as root or install the udev rule)";
        if (err)
            *err = m_err;
        return false;
    }

    // Read the full descriptor set through usbfs to find the bulk endpoints.
    struct usbdevfs_ctrltransfer ctrl;
    std::memset(&ctrl, 0, sizeof(ctrl));
    unsigned char buf[1024];
    ctrl.bRequestType = 0x80;
    ctrl.bRequest = 6; // GET_DESCRIPTOR
    ctrl.wValue = 0x0200; // configuration
    ctrl.wIndex = 0;
    ctrl.wLength = sizeof(buf);
    ctrl.timeout = 2000;
    ctrl.data = buf;
    int n = ioctl(m_fd, USBDEVFS_CONTROL, &ctrl);
    int iface = 0;
    unsigned char epIn = 0, epOut = 0;
    if (n < 9 || !parseDescriptors(QByteArray(reinterpret_cast<char *>(buf), n), &iface, &epIn, &epOut)) {
        // Fall back to the standard Rockchip endpoints.
        iface = 0;
        epIn = 0x81;
        epOut = 0x01;
    }
    m_iface = iface;
    m_epIn = epIn;
    m_epOut = epOut;

    int ifn = m_iface;
    if (ioctl(m_fd, USBDEVFS_CLAIMINTERFACE, &ifn) < 0) {
        const int e = errno;
        if (e == EBUSY) {
            int disc = m_iface;
            ioctl(m_fd, USBDEVFS_DISCONNECT, &disc);
            ifn = m_iface;
            if (ioctl(m_fd, USBDEVFS_CLAIMINTERFACE, &ifn) < 0) {
                m_err = QString("Cannot claim USB interface: %1")
                            .arg(QString::fromLocal8Bit(strerror(errno)));
                ::close(m_fd);
                m_fd = -1;
                if (err)
                    *err = m_err;
                return false;
            }
        } else {
            // Some device nodes deny the claim until the first transfer;
            // continue and let the first command report a real error.
        }
    }
    return true;
}

void Rockusb::close()
{
    if (m_fd >= 0) {
        int ifn = m_iface;
        ioctl(m_fd, USBDEVFS_RELEASEINTERFACE, &ifn);
        ::close(m_fd);
        m_fd = -1;
    }
}

bool Rockusb::bulkOut(const char *data, int len)
{
    int done = 0;
    while (done < len) {
        int chunk = len - done;
        if (chunk > 16384)
            chunk = 16384;
        struct usbdevfs_bulktransfer bt;
        std::memset(&bt, 0, sizeof(bt));
        bt.ep = m_epOut;
        bt.len = chunk;
        bt.timeout = 10000;
        bt.data = const_cast<char *>(data + done);
        int r = ioctl(m_fd, USBDEVFS_BULK, &bt);
        if (r < 0) {
            m_err = QString("USB write failed (%1)").arg(QString::fromLocal8Bit(strerror(errno)));
            return false;
        }
        if (r == 0)
            continue;
        done += r;
    }
    return true;
}

bool Rockusb::bulkIn(char *data, int len)
{
    int done = 0;
    int loops = 0;
    while (done < len) {
        int chunk = len - done;
        if (chunk > 16384)
            chunk = 16384;
        struct usbdevfs_bulktransfer bt;
        std::memset(&bt, 0, sizeof(bt));
        bt.ep = m_epIn;
        bt.len = chunk;
        bt.timeout = 10000;
        bt.data = data + done;
        int r = ioctl(m_fd, USBDEVFS_BULK, &bt);
        if (r < 0) {
            if (errno == EINTR && ++loops < 100)
                continue;
            m_err = QString("USB read failed (%1)").arg(QString::fromLocal8Bit(strerror(errno)));
            return false;
        }
        if (r == 0)
            continue;
        done += r;
    }
    return true;
}

bool Rockusb::controlOut(quint8 request, quint16 value, quint16 index, const char *data, int len)
{
    struct usbdevfs_ctrltransfer ctrl;
    std::memset(&ctrl, 0, sizeof(ctrl));
    ctrl.bRequestType = 0x40;
    ctrl.bRequest = request;
    ctrl.wValue = value;
    ctrl.wIndex = index;
    ctrl.wLength = quint16(len);
    ctrl.timeout = 10000;
    ctrl.data = const_cast<char *>(data);
    int r = ioctl(m_fd, USBDEVFS_CONTROL, &ctrl);
    if (r != len) {
        m_err = QString("USB control request 0x%1 failed (%2)")
                    .arg(request, 0, 16).arg(QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    return true;
}

bool Rockusb::sendCbw(quint8 code, quint8 flags, quint8 cbwLen, quint32 transferLen,
                      quint8 reserved, quint32 address, quint16 length, quint32 *tag)
{
    QByteArray cbw(31, '\0');
    put32(cbw, 0, 0x43425355);          // "USBC"
    m_tag = (m_tag * 1103515245u + 12345u) & 0x7fffffff;
    if (m_tag == 0)
        m_tag = 1;
    put32(cbw, 4, m_tag);
    put32(cbw, 8, transferLen);
    cbw[12] = char(flags);
    cbw[13] = 0;                        // LUN
    cbw[14] = char(cbwLen);
    cbw[15] = char(code);
    cbw[16] = char(reserved);
    put32(cbw, 17, address);
    cbw[21] = 0;
    put16(cbw, 22, length);
    if (!bulkOut(cbw.constData(), cbw.size()))
        return false;
    if (tag)
        *tag = m_tag;
    return true;
}

bool Rockusb::readCsw(quint32 tag, quint8 *status, quint32 *residue)
{
    QByteArray csw(13, '\0');
    if (!bulkIn(csw.data(), 13))
        return false;
    quint32 sig = le32(csw, 0);
    quint32 rtag = le32(csw, 4);
    if (sig != 0x53425355 || rtag != tag) {
        m_err = "Unexpected device reply (CSW mismatch).";
        return false;
    }
    if (residue)
        *residue = le32(csw, 8);
    if (status)
        *status = quint8(csw.at(12));
    return true;
}

bool Rockusb::testUnitReady(int *status)
{
    quint32 tag = 0;
    quint8 st = 0;
    if (!sendCbw(0x00, 0x80, 0x06, 0, 0, 0, 0, &tag))
        return false;
    if (!readCsw(tag, &st))
        return false;
    if (status)
        *status = st;
    return st == 0;
}

bool Rockusb::readChipInfo(QByteArray *out)
{
    quint32 tag = 0;
    quint8 st = 0;
    if (!sendCbw(0x1b, 0x80, 0x06, 16, 0, 0, 0, &tag))
        return false;
    QByteArray data(16, '\0');
    if (!bulkIn(data.data(), 16))
        return false;
    if (!readCsw(tag, &st))
        return false;
    *out = data;
    return st == 0;
}

bool Rockusb::readFlashId(QByteArray *out)
{
    quint32 tag = 0;
    quint8 st = 0;
    if (!sendCbw(0x01, 0x80, 0x06, 5, 0, 0, 0, &tag))
        return false;
    QByteArray data(5, '\0');
    if (!bulkIn(data.data(), 5))
        return false;
    if (!readCsw(tag, &st))
        return false;
    *out = data;
    return st == 0;
}

bool Rockusb::readFlashInfo(QByteArray *out)
{
    quint32 tag = 0;
    quint8 st = 0;
    if (!sendCbw(0x1a, 0x80, 0x06, 11, 0, 0, 0, &tag))
        return false;
    QByteArray data(512, '\0');
    if (!bulkIn(data.data(), 512))
        return false;
    data = data.left(11);
    if (!readCsw(tag, &st))
        return false;
    *out = data;
    return st == 0;
}

bool Rockusb::readCapability(QByteArray *out)
{
    quint32 tag = 0;
    quint8 st = 0;
    if (!sendCbw(0xaa, 0x80, 0x06, 8, 0, 0, 0, &tag))
        return false;
    QByteArray data(8, '\0');
    if (!bulkIn(data.data(), 8))
        return false;
    if (!readCsw(tag, &st))
        return false;
    *out = data;
    return st == 0;
}

bool Rockusb::readLba(quint32 pos, quint16 count, QByteArray *out)
{
    quint32 tag = 0;
    quint8 st = 0;
    const quint32 total = quint32(count) * 512u;
    if (!sendCbw(0x14, 0x80, 0x0a, total, 0, pos, count, &tag))
        return false;
    QByteArray data(int(total), '\0');
    if (!bulkIn(data.data(), int(total)))
        return false;
    if (!readCsw(tag, &st))
        return false;
    if (st != 0)
        return false;
    *out = data;
    return true;
}

bool Rockusb::writeLba(quint32 pos, quint16 count, const QByteArray &data)
{
    quint32 tag = 0;
    quint8 st = 0;
    const quint32 total = quint32(count) * 512u;
    if (quint32(data.size()) < total) {
        m_err = "Internal error: short write buffer.";
        return false;
    }
    if (!sendCbw(0x15, 0x00, 0x0a, total, 0, pos, count, &tag))
        return false;
    if (!bulkOut(data.constData(), int(total)))
        return false;
    if (!readCsw(tag, &st))
        return false;
    if (st != 0) {
        m_err = "Device refused the write (bad LBA or flash error).";
        return false;
    }
    return true;
}

bool Rockusb::eraseLba(quint32 pos, quint16 count)
{
    quint32 tag = 0;
    quint8 st = 0;
    if (!sendCbw(0x25, 0x00, 0x0a, 0, 0, pos, count, &tag))
        return false;
    if (!readCsw(tag, &st))
        return false;
    if (st != 0) {
        m_err = "Erase failed.";
        return false;
    }
    return true;
}

bool Rockusb::resetDevice(quint8 subcode)
{
    quint32 tag = 0;
    quint8 st = 0;
    if (!sendCbw(0xff, 0x00, 0x06, 0, subcode, 0, 0, &tag))
        return false;
    // The device may reset before it answers; ignore a read failure here.
    if (!readCsw(tag, &st))
        return true;
    return st == 0;
}

bool Rockusb::deviceRequest(quint16 request, const QByteArray &data)
{
    QByteArray buf = data;
    bool pendPacket = false;
    int size = buf.size();
    const int rem = size % 4096;
    if (rem == 4095) {
        buf.append('\0');
        ++size;
    } else if (rem == 4094) {
        pendPacket = true;
    }
    quint16 crc = crc16Ccitt(buf.left(size));
    char crcBytes[2] = { char((crc >> 8) & 0xff), char(crc & 0xff) };
    buf.append(crcBytes, 2);
    size += 2;

    int sent = 0;
    while (sent < size) {
        int n = size - sent;
        if (n > 4096)
            n = 4096;
        if (!controlOut(0x0c, 0, request, buf.constData() + sent, n))
            return false;
        sent += n;
    }
    if (pendPacket) {
        char fill = 0;
        if (!controlOut(0x0c, 0, request, &fill, 1))
            return false;
    }
    return true;
}
