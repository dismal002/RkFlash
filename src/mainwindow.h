#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QHash>
#include <QList>

class QLabel;
class QLineEdit;
class QCheckBox;
class QProgressBar;
class QRadioButton;
class QToolButton;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QWidget;
class FlashWorker;
class LedWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

    bool loadFirmware(const QString &file);

protected:
    void closeEvent(QCloseEvent *event);

private slots:
    void onFirmwareClicked();
    void onStopClicked();
    void onExitClicked();
    void onLanguageClicked();
    void onModeToggled();
    void onDemoButtonClicked();
    void onDemoToggled(bool checked);
    void onDeviceShown(const QString &key, int id, int port, const QString &usbType,
                       const QString &chip, const QString &devPath);
    void onStatusChanged(const QString &key, const QString &text, int percent);
    void onResultReady(const QString &key, int id, int port, bool ok, int seconds,
                       const QString &usbType, const QString &msg);
    void onLogLine(const QString &line);

private:
    void buildUi();
    void buildIcons();
    void applyLanguage(bool chinese);
    void resetResults();
    void setPortRow(int port, const QString &type, int id, const QString &prompt,
                    int colorState); // 0 none, 1 active, 2 ok, 3 fail
    void updateStats();
    static QString formatTime(int seconds);

    QToolButton *m_fwButton;
    QToolButton *m_stopButton;
    QToolButton *m_demoButton;
    QToolButton *m_langButton;
    QToolButton *m_exitButton;
    QRadioButton *m_upgradeRadio;
    QRadioButton *m_restoreRadio;
    QCheckBox *m_demoCheck;
    QLabel *m_fwVerLabel;
    QLabel *m_loaderVerLabel;
    QLabel *m_chipLabel;
    QLineEdit *m_fwPathEdit;
    QProgressBar *m_progress;
    QTreeWidget *m_tree;
    QTableWidget *m_failTable;
    QTableWidget *m_succTable;
    QLabel *m_successValue;
    QLabel *m_failValue;
    QLabel *m_totalValue;
    LedWidget *m_led;

    QWidget *m_wizardBox;
    QList<QLabel *> m_wizardLabels;
    QLabel *m_fwCaption;
    QLabel *m_successCaption;
    QLabel *m_failCaption;
    QLabel *m_totalCaption;
    QLabel *m_wizardCaption;

    QTreeWidgetItem *m_rootItem;
    QTreeWidgetItem *m_hubItem;
    QTreeWidgetItem *m_portItems[17];

    FlashWorker *m_worker;

    bool m_running;
    bool m_chinese;
    int m_success;
    int m_fail;
    QHash<QString, int> m_keyPort;
    QHash<QString, int> m_keyId;
    QHash<int, QString> m_portKey;
};

#endif
