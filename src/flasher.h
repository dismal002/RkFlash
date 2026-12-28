#ifndef FLASHER_H
#define FLASHER_H

#include <QMutex>
#include <QSet>
#include <QString>
#include <QThread>

#include "rkimage.h"
#include "rkusb.h"

// Background worker: scans USB ports and flashes devices with the loaded image.
class FlashWorker : public QThread {
    Q_OBJECT
public:
    explicit FlashWorker(QObject *parent = 0);

    void setFirmware(const QString &path);
    void setMode(bool restore);
    void setDemo(bool demo);
    void setRunning(bool run);
    void retryFailed();
    void shutdown();

signals:
    void deviceShown(const QString &key, int id, int port, const QString &usbType,
                     const QString &chip, const QString &devPath);
    void statusChanged(const QString &key, const QString &text, int percent);
    void resultReady(const QString &key, int id, int port, bool ok, int seconds,
                     const QString &usbType, const QString &msg);
    void logLine(const QString &msg);

protected:
    void run();

private:
    bool aborted();
    void runDemo(const RkImage &img);
    void processReal(const UsbDevice &startDev, const QString &key, int id,
                     const RkImage &img, bool restore);
    bool openDevice(const UsbDevice &dev, Rockusb *comm, QString *err);
    bool writeLoader(Rockusb &comm, const RkImage &img, QString *err);
    bool writePartitions(Rockusb &comm, const RkImage &img, const QString &key, QString *err);
    bool writePartition(Rockusb &comm, const RkImage &img, int index, quint32 lba,
                        quint64 *done, quint64 total, const QString &key, QString *err);
    bool writeSparse(Rockusb &comm, const RkImage &img, int index, quint32 lba,
                     quint64 *done, quint64 total, const QString &key, QString *err);
    bool eraseFlash(Rockusb &comm, const RkImage &img, const QString &key, QString *err);
    void emitStatus(const QString &key, const QString &text, int percent);

    mutable QMutex m_mutex;
    QString m_fwPath;
    bool m_running;
    bool m_restore;
    bool m_demo;
    bool m_abort;
    bool m_quit;
    bool m_retry;
    quint64 m_generation;
};

#endif
