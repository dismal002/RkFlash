#include "flasher.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>

#include <algorithm>
#include <cstring>

namespace {

quint32 rd32(const char *p)
{
    const unsigned char *b = reinterpret_cast<const unsigned char *>(p);
    return quint32(b[0]) | (quint32(b[1]) << 8) | (quint32(b[2]) << 16) | (quint32(b[3]) << 24);
}

quint16 rd16(const char *p)
{
    const unsigned char *b = reinterpret_cast<const unsigned char *>(p);
    return quint16(b[0]) | (quint16(b[1]) << 8);
}

bool isSkippedPartition(const RkPartition &p)
{
    const QString n = p.name.toLower();
    if (n == "package-file" || n == "bootloader" || n == "backup" ||
        n == "reserved" || n == "loader" || n == "idblock")
        return true;
    if (p.file.compare("RESERVED", Qt::CaseInsensitive) == 0)
        return true;
    if (p.size == 0 || p.size == 0xffffffffu)
        return true;
    return false;
}

} // namespace

FlashWorker::FlashWorker(QObject *parent)
    : QThread(parent), m_running(false), m_restore(false), m_demo(false),
      m_abort(false), m_quit(false), m_retry(false), m_generation(1)
{
}

void FlashWorker::setFirmware(const QString &path)
{
    QMutexLocker lock(&m_mutex);
    m_fwPath = path;
    ++m_generation;
    m_retry = true;
    m_abort = false;
}

void FlashWorker::setMode(bool restore)
{
    QMutexLocker lock(&m_mutex);
    m_restore = restore;
}

void FlashWorker::setDemo(bool demo)
{
    QMutexLocker lock(&m_mutex);
    m_demo = demo;
    m_retry = true;
    m_abort = false;
}

void FlashWorker::setRunning(bool run)
{
    QMutexLocker lock(&m_mutex);
    m_running = run;
    if (run) {
        m_abort = false;
        m_retry = true;
    } else {
        m_abort = true;
    }
}

void FlashWorker::retryFailed()
{
    QMutexLocker lock(&m_mutex);
    m_retry = true;
}

void FlashWorker::shutdown()
{
    QMutexLocker lock(&m_mutex);
    m_quit = true;
    m_abort = true;
    m_running = false;
}

bool FlashWorker::aborted()
{
    QMutexLocker lock(&m_mutex);
    return m_abort || m_quit;
}

void FlashWorker::emitStatus(const QString &key, const QString &text, int percent)
{
    emit statusChanged(key, text, percent);
}

void FlashWorker::run()
{
    quint64 lastGen = 0;
    RkImage img;
    bool imgOk = false;
    m_retry = true;
    bool demoDone = false;
    int nextId = 1;
    QSet<QString> handled;

    for (;;) {
        QString path;
        bool running, demo, restore, doRetry;
        quint64 gen;
        {
            QMutexLocker lock(&m_mutex);
            if (m_quit)
                break;
            path = m_fwPath;
            running = m_running;
            demo = m_demo;
            restore = m_restore;
            doRetry = m_retry;
            m_retry = false;
            gen = m_generation;
        }

        if (gen != lastGen) {
            lastGen = gen;
            handled.clear();
            nextId = 1;
            demoDone = false;
            imgOk = !path.isEmpty() && img.load(path);
            if (!path.isEmpty() && imgOk) {
                emit logLine(QString("Firmware loaded: %1 (Chip %2, FW %3, Loader %4)")
                                 .arg(path, img.chip, img.firmwareVersion, img.loaderVersion));
            } else if (!path.isEmpty()) {
                emit logLine(QString("Loading firmware failed: %1").arg(path));
            }
        }
        if (doRetry) {
            handled.clear();
            demoDone = false;
        }

        if (demo) {
            if (running && imgOk && !demoDone) {
                emit logLine("Demo mode: simulating upgrade on virtual ports.");
                runDemo(img);
                demoDone = true;
            }
            msleep(120);
            continue;
        }

        QList<UsbDevice> devices = UsbScanner::scanRockusb();
        QSet<QString> present;
        for (int i = 0; i < devices.size(); ++i)
            present.insert(devices.at(i).key());
        // Forget ports whose device went away, so the next device plugged
        // into the same port is upgraded automatically.
        QSet<QString>::iterator hit = handled.begin();
        while (hit != handled.end()) {
            QString k = *hit;
            if (k.startsWith("seen:"))
                k = k.mid(5);
            if (!present.contains(k))
                hit = handled.erase(hit);
            else
                ++hit;
        }
        for (int i = 0; i < devices.size(); ++i) {
            const UsbDevice &d = devices.at(i);
            const QString key = d.key();
            if (handled.contains(key))
                continue;
            if (!running || !imgOk) {
                // Still announce newly attached devices; they wait for Start.
                if (!handled.contains("seen:" + key)) {
                    int id = nextId++;
                    handled.insert("seen:" + key);
                    emit deviceShown(key, id, d.port, d.usbType, d.chip, d.devPath);
                }
                continue;
            }
            int id = nextId++;
            handled.insert(key);
            emit deviceShown(key, id, d.port, d.usbType, d.chip, d.devPath);
            processReal(d, key, id, img, restore);
        }
        msleep(150);
    }
}

void FlashWorker::runDemo(const RkImage &img)
{
    for (int i = 1; i <= 3; ++i) {
        if (aborted())
            return;
        const QString key = QString("demo:%1").arg(i);
        const int port = i;
        const QString type = (i == 2) ? "Maskrom" : "Loader";
        emit deviceShown(key, i, port, type, img.chip, QString::number(port));
        QElapsedTimer timer;
        timer.start();

        QDateTime start = QDateTime::currentDateTime();
        bool ok = (i != 2);
        const char *steps[] = { "Download Boot", "Prepare IDB", "Download IDB",
                                "Download Firmware", "Upgrade OK" };
        for (int s = 0; s < 5; ++s) {
            if (aborted())
                return;
            emitStatus(key, steps[s], 10 + s * 22);
            msleep(180);
        }
        Q_UNUSED(start);
        const int seconds = int(timer.elapsed() / 1000);
        if (ok) {
            emitStatus(key, "Upgrade OK", 100);
            emit resultReady(key, i, port, true, seconds, type, "Upgrade OK");
            emit logLine(QString("Port[%1] ID %2: Upgrade OK").arg(port).arg(i));
        } else {
            emitStatus(key, "Upgrade Fail", 100);
            emit resultReady(key, i, port, false, seconds, type,
                             "Test Device failed: no flash response");
            emit logLine(QString("Port[%1] ID %2: Upgrade Fail (simulated)").arg(port).arg(i));
        }
    }
}

bool FlashWorker::openDevice(const UsbDevice &dev, Rockusb *comm, QString *err)
{
    // Retry a few times: right after re-enumeration the device node can be busy.
    for (int i = 0; i < 5; ++i) {
        if (comm->open(dev, err))
            return true;
        msleep(300);
    }
    return false;
}

bool FlashWorker::writeLoader(Rockusb &comm, const RkImage &img, QString *err)
{
    if (!img.hasBoot) {
        *err = "No loader block in firmware.";
        return false;
    }
    QByteArray idb;
    if (!img.buildIdb(&idb, err))
        return false;
    const quint32 startLba = 0x40;
    const int chunk = 32 * 512;
    quint32 lba = startLba;
    int off = 0;
    while (off < idb.size()) {
        if (aborted()) {
            *err = "Stopped by user.";
            return false;
        }
        int n = std::min(chunk, idb.size() - off);
        int sectors = (n + 511) / 512;
        QByteArray buf(sectors * 512, '\0');
        std::memcpy(buf.data(), idb.constData() + off, n);
        if (!comm.writeLba(lba, quint16(sectors), buf)) {
            *err = comm.lastError();
            return false;
        }
        lba += sectors;
        off += n;
    }
    return true;
}

bool FlashWorker::eraseFlash(Rockusb &comm, const RkImage &img, const QString &key, QString *err)
{
    Q_UNUSED(img);
    QByteArray info;
    quint32 totalSectors = 0;
    if (comm.readFlashInfo(&info) && info.size() >= 4)
        totalSectors = rd32(info.constData());
    if (totalSectors == 0 || totalSectors > 0x8000000u)
        totalSectors = 0x400000; // sane fallback: 2 GiB of sectors
    quint32 pos = 0;
    while (pos < totalSectors) {
        if (aborted()) {
            *err = "Stopped by user.";
            return false;
        }
        quint32 count = std::min<quint32>(0x8000, totalSectors - pos);
        if (!comm.eraseLba(pos, quint16(count))) {
            *err = comm.lastError();
            return false;
        }
        pos += count;
        int pct = 4 + int(quint64(pos) * 10 / totalSectors);
        emitStatus(key, "Lower Format", pct);
    }
    return true;
}

void FlashWorker::processReal(const UsbDevice &startDev, const QString &key, int id,
                              const RkImage &img, bool restore)
{
    QElapsedTimer timer;
    timer.start();
    QString type = startDev.usbType;
    UsbDevice dev = startDev;
    Rockusb comm;
    QString err;

    if (dev.usbType == "Maskrom") {
        emitStatus(key, "Download Boot Start", 1);
        emit logLine(QString("Port[%1] ID %2: downloading boot to DDR").arg(dev.port).arg(id));
        if (!openDevice(dev, &comm, &err)) {
            emitStatus(key, "Upgrade Fail", 100);
            emit resultReady(key, id, dev.port, false, 0, type, err);
            emit logLine(QString("Port[%1] ID %2: %3").arg(dev.port).arg(id).arg(err));
            return;
        }
        bool ok = true;
        for (int i = 0; i < img.entries471.size() && ok; ++i) {
            const RkBootEntry &e = img.entries471.at(i);
            ok = comm.deviceRequest(0x0471, img.bootEntryData(e, false));
            if (ok && e.delay)
                msleep(e.delay);
        }
        for (int i = 0; i < img.entries472.size() && ok; ++i) {
            const RkBootEntry &e = img.entries472.at(i);
            ok = comm.deviceRequest(0x0472, img.bootEntryData(e, false));
            if (ok && e.delay)
                msleep(e.delay);
        }
        if (!ok) {
            err = comm.lastError();
            comm.close();
            emitStatus(key, "Download Boot Fail", 100);
            emit resultReady(key, id, dev.port, false, int(timer.elapsed() / 1000), type, err);
            emit logLine(QString("Port[%1] ID %2: Download Boot failed: %3").arg(dev.port).arg(id).arg(err));
            return;
        }
        comm.close();
        emitStatus(key, "Download Boot OK", 2);

        // Wait for the device to come back as Loader on the same port.
        emitStatus(key, "Wait Loader", 3);
        bool found = false;
        for (int t = 0; t < 100 && !aborted(); ++t) {
            UsbDevice loader = UsbScanner::findLoaderOnPort(startDev.bus, startDev.devPath);
            if (loader.devnum != 0) {
                dev = loader;
                found = true;
                break;
            }
            msleep(150);
        }
        if (!found) {
            err = "Device did not enter Loader mode.";
            emitStatus(key, "Upgrade Fail", 100);
            emit resultReady(key, id, startDev.port, false, int(timer.elapsed() / 1000), type, err);
            emit logLine(QString("Port[%1] ID %2: %3").arg(dev.port).arg(id).arg(err));
            return;
        }
        type = "Loader";
        emit deviceShown(key, id, dev.port, "Loader", dev.chip, dev.devPath);
    }

    emitStatus(key, "Test Device Start", 4);
    if (!openDevice(dev, &comm, &err)) {
        emitStatus(key, "Upgrade Fail", 100);
        emit resultReady(key, id, dev.port, false, int(timer.elapsed() / 1000), type, err);
        emit logLine(QString("Port[%1] ID %2: %3").arg(dev.port).arg(id).arg(err));
        return;
    }

    bool ok = true;
    QByteArray chipInfo;
    if (ok && comm.readChipInfo(&chipInfo)) {
        QString devChip;
        for (int i = 0; i < 16; ++i) {
            char ch = chipInfo.at(i);
            if (ch >= 32 && ch < 127)
                devChip.append(QChar(ch));
        }
        emit logLine(QString("Port[%1] ID %2: Test Device OK (%3)").arg(dev.port).arg(id).arg(devChip.trimmed()));
    }
    emitStatus(key, "Test Device OK", 5);

    QByteArray caps;
    comm.readCapability(&caps);
    emitStatus(key, "Get FlashInfo", 6);
    QByteArray flashInfo;
    comm.readFlashInfo(&flashInfo);
    QByteArray flashId;
    comm.readFlashId(&flashId);

    if (restore) {
        emitStatus(key, "Lower Format Start", 7);
        if (!eraseFlash(comm, img, key, &err)) {
            comm.close();
            emitStatus(key, "Upgrade Fail", 100);
            emit resultReady(key, id, dev.port, false, int(timer.elapsed() / 1000), type, err);
            return;
        }
        emitStatus(key, "Lower Format OK", 14);
    }

    emitStatus(key, "Prepare IDB", 15);
    if (ok && !writeLoader(comm, img, &err)) {
        ok = false;
    }
    if (ok)
        emitStatus(key, "Download IDB OK", 18);

    if (ok && img.hasFirmware) {
        emitStatus(key, "Download Firmware Start", 19);
        ok = writePartitions(comm, img, key, &err);
    }

    if (ok) {
        emitStatus(key, "Reset Device", 99);
        comm.resetDevice(0);
        emitStatus(key, "Upgrade OK", 100);
    } else {
        emitStatus(key, "Upgrade Fail", 100);
    }
    comm.close();

    const int seconds = int(timer.elapsed() / 1000);
    emit resultReady(key, id, dev.port, ok, seconds, type, ok ? QString("Upgrade OK") : err);
    emit logLine(QString("Port[%1] ID %2: %3").arg(dev.port).arg(id).arg(ok ? "Upgrade OK" : ("Upgrade Fail - " + err)));
}

bool FlashWorker::writePartitions(Rockusb &comm, const RkImage &img, const QString &key, QString *err)
{
    const QHash<QString, quint32> pmap = img.parameterMap();
    quint64 total = 0;
    for (int i = 0; i < img.partitions.size(); ++i) {
        const RkPartition &p = img.partitions.at(i);
        if (isSkippedPartition(p) || p.name == "parameter")
            continue;
        total += quint64(p.size) + 511;
    }
    if (total == 0)
        total = 1;

    quint64 done = 0;
    for (int i = 0; i < img.partitions.size(); ++i) {
        const RkPartition &p = img.partitions.at(i);
        if (isSkippedPartition(p))
            continue;

        quint32 lba = p.flashAddr;
        if (p.name == "parameter") {
            lba = 0x2000; // parameter partition lives at LBA 0x2000
        } else if (lba == 0 || lba == 0xffffffffu) {
            if (pmap.contains(p.name))
                lba = pmap.value(p.name);
            else
                continue;
        }

        emitStatus(key, "Download " + p.name, 20 + int(done * 78 / total));
        if (!writePartition(comm, img, i, lba, &done, total, key, err))
            return false;
    }
    return true;
}

bool FlashWorker::writePartition(Rockusb &comm, const RkImage &img, int index, quint32 lba,
                                 quint64 *done, quint64 total, const QString &key, QString *err)
{
    const RkPartition &p = img.partitions.at(index);
    QByteArray magic;
    if (img.partitionDataRange(index, 0, 4, &magic) && magic.size() == 4 &&
        rd32(magic.constData()) == 0xed26ff3au) {
        return writeSparse(comm, img, index, lba, done, total, key, err);
    }

    const int chunk = 32 * 512;
    quint32 curLba = lba;
    quint64 off = 0;
    while (off < p.size) {
        if (aborted()) {
            *err = "Stopped by user.";
            return false;
        }
        quint64 len = std::min<quint64>(chunk, p.size - off);
        QByteArray data;
        if (!img.partitionDataRange(index, off, len, &data)) {
            *err = QString("Cannot read partition %1 from image.").arg(p.name);
            return false;
        }
        int sectors = int((len + 511) / 512);
        if (data.size() < sectors * 512)
            data.append(QByteArray(sectors * 512 - data.size(), '\0'));
        if (!comm.writeLba(curLba, quint16(sectors), data)) {
            *err = comm.lastError();
            return false;
        }
        curLba += sectors;
        off += len;
        *done += len;
        emitStatus(key, "Download " + p.name, 20 + int(*done * 78 / total));
    }
    return true;
}

bool FlashWorker::writeSparse(Rockusb &comm, const RkImage &img, int index, quint32 lba,
                              quint64 *done, quint64 total, const QString &key, QString *err)
{
    const RkPartition &p = img.partitions.at(index);
    QFile f(img.path);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = "Cannot open firmware file.";
        return false;
    }
    if (!f.seek(quint64(img.rkafOffset) + p.fileOffset)) {
        *err = "Cannot seek in firmware file.";
        return false;
    }
    QByteArray hdr = f.read(28);
    if (hdr.size() < 28) {
        *err = "Bad sparse image header.";
        return false;
    }
    const quint16 fileHdrSz = rd16(hdr.constData() + 8);
    const quint16 chunkHdrSz = rd16(hdr.constData() + 10);
    const quint32 blkSz = rd32(hdr.constData() + 12);
    const quint32 totalChunks = rd32(hdr.constData() + 20);
    if (fileHdrSz > 28)
        f.seek(quint64(img.rkafOffset) + p.fileOffset + fileHdrSz);

    QByteArray out;             // pending sector-aligned output
    quint32 curLba = lba;
    quint64 written = 0;

    const int chunkSectorsMax = 32;
    for (quint32 c = 0; c < totalChunks; ++c) {
        if (aborted()) {
            *err = "Stopped by user.";
            return false;
        }
        QByteArray ch = f.read(chunkHdrSz < 12 ? 12 : chunkHdrSz);
        if (ch.size() < 12) {
            *err = "Truncated sparse image.";
            return false;
        }
        const quint16 type = rd16(ch.constData());
        const quint32 chunkBlocks = rd32(ch.constData() + 4);
        const quint32 totalSz = rd32(ch.constData() + 8);
        const quint64 bytes = quint64(chunkBlocks) * blkSz;

        if (type == 0xcac1) { // raw
            quint64 left = bytes;
            while (left > 0) {
                if (aborted()) {
                    *err = "Stopped by user.";
                    return false;
                }
                int n = int(std::min<quint64>(16384, left));
                QByteArray d = f.read(n);
                if (d.size() < n) {
                    *err = "Truncated sparse data.";
                    return false;
                }
                out.append(d);
                left -= n;
                if (out.size() >= chunkSectorsMax * 512) {
                    if (!comm.writeLba(curLba, quint16(out.size() / 512), out)) {
                        *err = comm.lastError();
                        return false;
                    }
                    curLba += out.size() / 512;
                    written += out.size();
                    out.clear();
                    *done += 16384;
                    emitStatus(key, "Download " + p.name, 20 + int(*done * 78 / total));
                }
            }
        } else if (type == 0xcac2) { // fill
            QByteArray four = f.read(4);
            if (four.size() < 4) {
                *err = "Truncated sparse fill.";
                return false;
            }
            quint64 left = bytes;
            while (left > 0) {
                int n = int(std::min<quint64>(16384, left));
                int reps = n / 4;
                QByteArray d(reps * 4, '\0');
                for (int i = 0; i < reps; ++i)
                    std::memcpy(d.data() + i * 4, four.constData(), 4);
                out.append(d);
                left -= n;
                if (out.size() >= chunkSectorsMax * 512) {
                    if (!comm.writeLba(curLba, quint16(out.size() / 512), out)) {
                        *err = comm.lastError();
                        return false;
                    }
                    curLba += out.size() / 512;
                    written += out.size();
                    out.clear();
                    emitStatus(key, "Download " + p.name, 20 + int(*done * 78 / total));
                }
            }
        } else if (type == 0xcac3) { // don't care
            quint64 left = bytes;
            while (left > 0) {
                int n = int(std::min<quint64>(16384, left));
                out.append(QByteArray(n, '\0'));
                left -= n;
                if (out.size() >= chunkSectorsMax * 512) {
                    if (!comm.writeLba(curLba, quint16(out.size() / 512), out)) {
                        *err = comm.lastError();
                        return false;
                    }
                    curLba += out.size() / 512;
                    written += out.size();
                    out.clear();
                    emitStatus(key, "Download " + p.name, 20 + int(*done * 78 / total));
                }
            }
        } else if (type == 0xcac4) { // crc32
            f.read(totalSz > chunkHdrSz ? int(totalSz - chunkHdrSz) : 4);
        } else {
            *err = "Unknown sparse chunk type.";
            return false;
        }
    }
    if (!out.isEmpty()) {
        int sectors = (out.size() + 511) / 512;
        if (out.size() < sectors * 512)
            out.append(QByteArray(sectors * 512 - out.size(), '\0'));
        if (!comm.writeLba(curLba, quint16(sectors), out)) {
            *err = comm.lastError();
            return false;
        }
        written += out.size();
    }
    *done += written;
    emitStatus(key, "Download " + p.name, 20 + int(*done * 78 / total));
    return true;
}
