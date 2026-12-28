#include "mainwindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QRadioButton>
#include <QSplitter>
#include <QStyleFactory>
#include <QSvgRenderer>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtDebug>

#include "flasher.h"
#include "rkimage.h"

// ---------------------------------------------------------------------------
// LedWidget: glossy status LED at the top right.
// ---------------------------------------------------------------------------
class LedWidget : public QWidget {
public:
    explicit LedWidget(QWidget *parent = 0) : QWidget(parent), m_good(true)
    {
        setFixedSize(86, 86);
    }
    void setGood(bool good)
    {
        if (m_good != good) {
            m_good = good;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent *)
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QString path = m_good ? QStringLiteral(":/icons/led_green.svg")
                                    : QStringLiteral(":/icons/led_red.svg");
        QSvgRenderer r(path);
        if (!r.isValid())
            return;
        QSizeF box = r.viewBoxF().size();
        if (box.isEmpty())
            box = r.defaultSize();
        QRectF target = QRectF(0, 0, width(), height());
        if (!box.isEmpty()) {
            const qreal k = qMin(target.width() / box.width(), target.height() / box.height());
            const QSizeF sz(box.width() * k, box.height() * k);
            target = QRectF((width() - sz.width()) / 2.0, (height() - sz.height()) / 2.0,
                            sz.width(), sz.height());
        }
        r.render(&p, target);
    }

private:
    bool m_good;
};

// ---------------------------------------------------------------------------
// Small icons drawn with QPainter (no external files).
// ---------------------------------------------------------------------------
namespace {

// Render one of the redrawn SVG icons from the Qt resource bundle,
// fitted into size while preserving the aspect ratio.
QPixmap svgIcon(const QString &path, const QSize &size)
{
    QPixmap pm(size);
    pm.fill(Qt::transparent);
    QSvgRenderer r(path);
    if (!r.isValid())
        return pm;
    QSizeF box = r.viewBoxF().size();
    if (box.isEmpty())
        box = r.defaultSize();
    QRectF target(QPointF(0, 0), QSizeF(size));
    if (!box.isEmpty()) {
        const qreal k = qMin(target.width() / box.width(), target.height() / box.height());
        const QSizeF sz(box.width() * k, box.height() * k);
        target = QRectF((size.width() - sz.width()) / 2.0,
                        (size.height() - sz.height()) / 2.0, sz.width(), sz.height());
    }
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    r.render(&p, target);
    return pm;
}

QPixmap stopIcon(bool pause)
{
    return svgIcon(pause ? QStringLiteral(":/icons/pause.svg")
                         : QStringLiteral(":/icons/play.svg"), QSize(34, 34));
}

QPixmap drawComputerIcon(int s)
{
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal k = s / 16.0;
    p.setPen(QPen(QColor(80, 80, 80), 1));
    p.setBrush(QColor(120, 150, 190));
    p.drawRect(QRectF(1 * k, 2 * k, 14 * k, 9 * k));
    p.setBrush(QColor(220, 235, 255));
    p.drawRect(QRectF(2.5 * k, 3.5 * k, 11 * k, 6 * k));
    p.setBrush(QColor(140, 140, 140));
    p.drawRect(QRectF(6 * k, 11 * k, 4 * k, 2 * k));
    p.drawRect(QRectF(4 * k, 13 * k, 8 * k, 2 * k));
    return pm;
}

QPixmap drawHubIcon(int s)
{
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal k = s / 16.0;
    p.setPen(QPen(QColor(70, 70, 70), 1));
    p.setBrush(QColor(170, 170, 170));
    p.drawRect(QRectF(2 * k, 4 * k, 12 * k, 8 * k));
    p.setBrush(QColor(80, 80, 80));
    p.drawRect(QRectF(4 * k, 6 * k, 8 * k, 3 * k));
    return pm;
}

QPixmap drawPortIcon(int s, bool ok)
{
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal k = s / 16.0;
    QColor c = ok ? QColor(30, 160, 30) : QColor(205, 30, 30);
    p.setPen(QPen(c.darker(130), 1));
    p.setBrush(c);
    p.drawEllipse(QRectF(2 * k, 2 * k, 12 * k, 12 * k));
    p.setPen(QPen(Qt::white, 1.4 * k));
    p.drawLine(QPointF(8 * k, 4.5 * k), QPointF(8 * k, 11.5 * k));
    p.drawLine(QPointF(4.5 * k, 8 * k), QPointF(11.5 * k, 8 * k));
    return pm;
}

QString appStyleSheet()
{
    return
        "QMainWindow, QWidget#central { background: #f0f0f0; }"
        "QToolButton { border: 1px solid transparent; background: transparent; padding: 2px 4px; }"
        "QToolButton:hover { border: 1px solid #a8a8a8; background: #e6e6e6; }"
        "QToolButton:pressed { background: #d8d8d8; }"
        "QLineEdit { background: #ffffff; border: 1px solid #7a9bc4; color: #000000; }"
        "QTreeWidget, QTableWidget { background: #ffffff; border: 1px solid #a0a0a0; }"
        "QHeaderView::section { background: #f0f0f0; border: 0px; border-right: 1px solid #d0d0d0;"
        "  border-bottom: 1px solid #d0d0d0; padding: 2px; font-weight: normal; }"
        "QProgressBar { border: 1px solid #a0a0a0; background: #ffffff; height: 18px; text-align: center; }"
        "QProgressBar::chunk { background: #3aa53a; }"
        "QGroupBox { border: 1px solid #b0b0b0; border-radius: 2px; margin-top: 7px; background: #f0f0f0; }"
        "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 8px; padding: 0 2px; }";
}

} // namespace

// ---------------------------------------------------------------------------

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_running(true), m_chinese(false), m_success(0), m_fail(0)
{
    setWindowTitle("FactoryTool(Release Vesion) v1.72.4");
    buildIcons();
    buildUi();
    applyLanguage(false);

    m_worker = new FlashWorker(this);
    connect(m_worker, SIGNAL(deviceShown(QString,int,int,QString,QString,QString)),
            this, SLOT(onDeviceShown(QString,int,int,QString,QString,QString)), Qt::QueuedConnection);
    connect(m_worker, SIGNAL(statusChanged(QString,QString,int)),
            this, SLOT(onStatusChanged(QString,QString,int)), Qt::QueuedConnection);
    connect(m_worker, SIGNAL(resultReady(QString,int,int,bool,int,QString,QString)),
            this, SLOT(onResultReady(QString,int,int,bool,int,QString,QString)), Qt::QueuedConnection);
    connect(m_worker, SIGNAL(logLine(QString)), this, SLOT(onLogLine(QString)), Qt::QueuedConnection);
    m_worker->start();
}

MainWindow::~MainWindow()
{
    if (m_worker) {
        m_worker->shutdown();
        if (!m_worker->wait(3000))
            m_worker->terminate();
    }
}

void MainWindow::buildIcons()
{
}

void MainWindow::buildUi()
{
    QWidget *central = new QWidget(this);
    central->setObjectName("central");
    setCentralWidget(central);
    central->setStyleSheet(appStyleSheet());
    resize(998, 752);

    QFont uiFont("DejaVu Sans");
    uiFont.setPointSize(8);
    QFont smallFont("DejaVu Sans");
    smallFont.setPointSize(8);
    central->setFont(uiFont);

    QVBoxLayout *mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(4, 2, 4, 4);
    mainLayout->setSpacing(4);

    // ---- Top bar ----------------------------------------------------------
    QWidget *topBar = new QWidget(central);
    topBar->setFixedHeight(86);
    QHBoxLayout *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(2, 0, 2, 0);
    topLayout->setSpacing(2);

    m_fwButton = new QToolButton(topBar);
    m_fwButton->setText("Firmware");
    m_fwButton->setIcon(QIcon(svgIcon(":/icons/firmware.svg", QSize(34, 30))));
    m_fwButton->setIconSize(QSize(34, 30));
    m_fwButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_fwButton->setMinimumHeight(52);
    connect(m_fwButton, SIGNAL(clicked()), this, SLOT(onFirmwareClicked()));

    m_stopButton = new QToolButton(topBar);
    m_stopButton->setText("Stop");
    m_stopButton->setIcon(QIcon(stopIcon(true)));
    m_stopButton->setIconSize(QSize(34, 34));
    m_stopButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_stopButton->setMinimumSize(86, 52);
    connect(m_stopButton, SIGNAL(clicked()), this, SLOT(onStopClicked()));

    m_upgradeRadio = new QRadioButton("Upgrade", topBar);
    m_restoreRadio = new QRadioButton("Restore", topBar);
    m_upgradeRadio->setChecked(true);
    connect(m_upgradeRadio, SIGNAL(toggled(bool)), this, SLOT(onModeToggled()));
    connect(m_restoreRadio, SIGNAL(toggled(bool)), this, SLOT(onModeToggled()));

    QWidget *radioBox = new QWidget(topBar);
    QVBoxLayout *radioLayout = new QVBoxLayout(radioBox);
    radioLayout->setContentsMargins(8, 10, 8, 4);
    radioLayout->setSpacing(8);
    radioLayout->addWidget(m_upgradeRadio);
    radioLayout->addWidget(m_restoreRadio);

    m_demoButton = new QToolButton(topBar);
    m_demoButton->setText("Demo");
    m_demoButton->setIcon(QIcon(svgIcon(":/icons/demo.svg", QSize(32, 30))));
    m_demoButton->setIconSize(QSize(32, 30));
    m_demoButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_demoButton->setMinimumHeight(52);
    connect(m_demoButton, SIGNAL(clicked()), this, SLOT(onDemoButtonClicked()));

    m_langButton = new QToolButton(topBar);
    m_langButton->setText("Language");
    m_langButton->setIcon(QIcon(svgIcon(":/icons/language.svg", QSize(30, 30))));
    m_langButton->setIconSize(QSize(30, 30));
    m_langButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_langButton->setMinimumHeight(52);
    connect(m_langButton, SIGNAL(clicked()), this, SLOT(onLanguageClicked()));

    m_exitButton = new QToolButton(topBar);
    m_exitButton->setText("Exit");
    m_exitButton->setIcon(QIcon(svgIcon(":/icons/exit.svg", QSize(30, 30))));
    m_exitButton->setIconSize(QSize(30, 30));
    m_exitButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_exitButton->setMinimumHeight(52);
    connect(m_exitButton, SIGNAL(clicked()), this, SLOT(onExitClicked()));

    QWidget *infoBox = new QWidget(topBar);
    QVBoxLayout *infoLayout = new QVBoxLayout(infoBox);
    infoLayout->setContentsMargins(0, 16, 0, 0);
    infoLayout->setSpacing(5);
    m_fwVerLabel = new QLabel(infoBox);
    m_loaderVerLabel = new QLabel(infoBox);
    m_chipLabel = new QLabel(infoBox);
    infoLayout->addWidget(m_fwVerLabel);
    infoLayout->addWidget(m_loaderVerLabel);
    infoLayout->addWidget(m_chipLabel);
    infoBox->setMinimumWidth(175);

    m_led = new LedWidget(topBar);

    topLayout->addWidget(m_fwButton);
    topLayout->addWidget(m_stopButton);
    topLayout->addWidget(radioBox);
    topLayout->addSpacing(40);
    topLayout->addWidget(m_demoButton);
    topLayout->addWidget(m_langButton);
    topLayout->addWidget(m_exitButton);
    topLayout->addStretch(1);
    topLayout->addWidget(infoBox);
    topLayout->addWidget(m_led);

    mainLayout->addWidget(topBar);

    // ---- Firmware path row ------------------------------------------------
    QWidget *fwRow = new QWidget(central);
    QHBoxLayout *fwRowLayout = new QHBoxLayout(fwRow);
    fwRowLayout->setContentsMargins(4, 0, 4, 0);
    fwRowLayout->setSpacing(6);
    m_fwCaption = new QLabel("Firmware", fwRow);
    m_fwCaption->setMinimumWidth(58);
    fwRowLayout->addWidget(m_fwCaption);
    m_fwPathEdit = new QLineEdit(fwRow);
    m_fwPathEdit->setReadOnly(true);
    m_fwPathEdit->setFixedHeight(22);
    m_fwPathEdit->setStyleSheet(
        "QLineEdit { background: #ffffff; border: 1px solid #8aa4c8; color: #000000;"
        " selection-background-color: #2a7fd4; selection-color: #ffffff; }");
    fwRowLayout->addWidget(m_fwPathEdit, 1);
    fwRowLayout->addSpacing(300);
    mainLayout->addWidget(fwRow);

    // ---- Demo check + progress -------------------------------------------
    QWidget *progRow = new QWidget(central);
    progRow->setFixedHeight(28);
    QHBoxLayout *progLayout = new QHBoxLayout(progRow);
    progLayout->setContentsMargins(4, 0, 4, 0);
    progLayout->setSpacing(10);
    m_demoCheck = new QCheckBox(fwRow);
    m_demoCheck->setObjectName("demoCheck");
    m_demoCheck->setText("Demo");
    m_demoCheck->setFixedWidth(78);
    connect(m_demoCheck, SIGNAL(toggled(bool)), this, SLOT(onDemoToggled(bool)));
    progLayout->addWidget(m_demoCheck);
    m_progress = new QProgressBar(progRow);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(20);
    m_progress->setMinimumWidth(300);
    progLayout->addWidget(m_progress, 1);
    mainLayout->addWidget(progRow);

    // ---- Middle: fail grid | device tree | success grid -------------------
    QWidget *mid = new QWidget(central);
    QHBoxLayout *midLayout = new QHBoxLayout(mid);
    midLayout->setContentsMargins(0, 4, 0, 0);
    midLayout->setSpacing(6);

    m_failTable = new QTableWidget(0, 2, mid);
    m_failTable->setFixedWidth(178);
    m_failTable->setHorizontalHeaderLabels(QStringList() << "ID" << "Fail");
    m_failTable->verticalHeader()->setVisible(false);
    m_failTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_failTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_failTable->horizontalHeader()->setFixedHeight(26);
    m_failTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_failTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_failTable->setShowGrid(true);
    m_failTable->setFocusPolicy(Qt::NoFocus);

    m_tree = new QTreeWidget(mid);
    m_tree->setColumnCount(4);
    m_tree->setHeaderLabels(QStringList() << "Device List" << "Device Type"
                                                    << "ID" << "Upgrade Prompt");
    m_tree->header()->setFixedHeight(26);
    m_tree->setColumnWidth(0, 185);
    m_tree->setColumnWidth(1, 100);
    m_tree->setColumnWidth(2, 105);
    m_tree->setColumnWidth(3, 140);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setIndentation(20);
    m_tree->setFocusPolicy(Qt::NoFocus);
    m_tree->setSelectionMode(QAbstractItemView::NoSelection);
    m_tree->setIconSize(QSize(16, 16));

    m_succTable = new QTableWidget(0, 2, mid);
    m_succTable->setFixedWidth(198);
    m_succTable->setHorizontalHeaderLabels(QStringList() << "ID" << "Success");
    m_succTable->verticalHeader()->setVisible(false);
    m_succTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_succTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_succTable->horizontalHeader()->setFixedHeight(26);
    m_succTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_succTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_succTable->setShowGrid(true);
    m_succTable->setFocusPolicy(Qt::NoFocus);

    midLayout->addWidget(m_failTable);
    midLayout->addWidget(m_tree, 1);
    midLayout->addWidget(m_succTable);
    mainLayout->addWidget(mid, 1);

    // Build the port tree (My Computer > RootHub20 > Port[1..16]).
    m_rootItem = new QTreeWidgetItem(m_tree);
    m_rootItem->setText(0, "My Computer");
    m_rootItem->setIcon(0, QIcon(drawComputerIcon(16)));
    m_hubItem = new QTreeWidgetItem(m_rootItem);
    m_hubItem->setText(0, "RootHub20");
    m_hubItem->setIcon(0, QIcon(drawHubIcon(16)));
    for (int i = 1; i <= 16; ++i) {
        QTreeWidgetItem *it = new QTreeWidgetItem(m_hubItem);
        it->setText(0, QString("Port[%1]").arg(i));
        it->setIcon(0, QIcon(drawPortIcon(16, false)));
        it->setSizeHint(0, QSize(0, 21));
        m_portItems[i] = it;
    }
    m_portItems[0] = 0;
    m_tree->expandAll();

    // ---- Bottom: wizard + statistics --------------------------------------
    QWidget *bottom = new QWidget(central);
    bottom->setFixedHeight(158);
    QHBoxLayout *bottomLayout = new QHBoxLayout(bottom);
    bottomLayout->setContentsMargins(4, 2, 4, 2);
    bottomLayout->setSpacing(12);

    QGroupBox *wizard = new QGroupBox("Wizard:", bottom);
    m_wizardBox = wizard;
    QVBoxLayout *wizLayout = new QVBoxLayout(wizard);
    wizLayout->setContentsMargins(10, 10, 8, 6);
    wizLayout->setSpacing(6);
    const char *wizardEn[5] = {
        "1.First use,Tag USB port:plug device in,record ID showing on the tool.Tag all.",
        "2.After plugging device in,connect another until device is doing upgrade.",
        "3.led is green,plug device in;led is red,do not plug device in or out.",
        "4.After finishing upgrade,green to show success,red to show failure.",
        "5.To show successful device on the right of grid and failed device on the left of grid."
    };
    for (int i = 0; i < 5; ++i) {
        QLabel *w = new QLabel(QString::fromLatin1(wizardEn[i]), wizard);
        w->setFont(smallFont);
        m_wizardLabels.append(w);
        wizLayout->addWidget(w);
    }
    wizLayout->addStretch(1);

    QWidget *statsBox = new QWidget(bottom);
    statsBox->setFixedWidth(196);
    QGridLayout *statsLayout = new QGridLayout(statsBox);
    statsLayout->setContentsMargins(10, 24, 4, 10);
    statsLayout->setHorizontalSpacing(26);
    statsLayout->setVerticalSpacing(24);

    m_successCaption = new QLabel("Success:", statsBox);
    m_failCaption = new QLabel("Fail:", statsBox);
    m_totalCaption = new QLabel("Total:", statsBox);
    m_successValue = new QLabel("0", statsBox);
    m_failValue = new QLabel("0", statsBox);
    m_totalValue = new QLabel("0", statsBox);
    QFont valueFont("DejaVu Sans", 10, QFont::Bold);
    m_successValue->setFont(valueFont);
    m_failValue->setFont(valueFont);
    m_totalValue->setFont(valueFont);
    m_successValue->setStyleSheet("color: #14c814;");
    m_failValue->setStyleSheet("color: #e01414;");
    m_totalValue->setStyleSheet("color: #000000;");

    statsLayout->addWidget(m_successCaption, 0, 0);
    statsLayout->addWidget(m_successValue, 0, 1);
    statsLayout->addWidget(m_failCaption, 1, 0);
    statsLayout->addWidget(m_failValue, 1, 1);
    statsLayout->addWidget(m_totalCaption, 2, 0);
    statsLayout->addWidget(m_totalValue, 2, 1);
    statsLayout->setRowStretch(3, 1);

    bottomLayout->addWidget(wizard, 1);
    bottomLayout->addWidget(statsBox);
    mainLayout->addWidget(bottom);
}

void MainWindow::applyLanguage(bool chinese)
{
    m_chinese = chinese;
    if (chinese) {
        setWindowTitle("FactoryTool(Release Vesion) v1.72.4");
        m_fwButton->setText(QString::fromUtf8("固件"));
        m_stopButton->setText(m_running ? QString::fromUtf8("停止") : QString::fromUtf8("开始"));
        m_upgradeRadio->setText(QString::fromUtf8("升级"));
        m_restoreRadio->setText(QString::fromUtf8("恢复"));
        m_demoButton->setText(QString::fromUtf8("演示"));
        m_langButton->setText(QString::fromUtf8("语言"));
        m_exitButton->setText(QString::fromUtf8("退出"));
        m_fwCaption->setText(QString::fromUtf8("固件"));
        m_demoCheck->setText(QString::fromUtf8("演示"));
        m_wizardBox->setWindowTitle("Wizard:");
        m_tree->setHeaderLabels(QStringList() << QString::fromUtf8("设备列表") << QString::fromUtf8("设备类型")
                                              << "ID" << QString::fromUtf8("升级提示"));
        m_failTable->setHorizontalHeaderLabels(QStringList() << "ID" << QString::fromUtf8("失败"));
        m_succTable->setHorizontalHeaderLabels(QStringList() << "ID" << QString::fromUtf8("成功"));
        m_successCaption->setText(QString::fromUtf8("成功:"));
        m_failCaption->setText(QString::fromUtf8("失败:"));
        m_totalCaption->setText(QString::fromUtf8("总数:"));
    } else {
        setWindowTitle("FactoryTool(Release Vesion) v1.72.4");
        m_fwButton->setText("Firmware");
        m_stopButton->setText(m_running ? "Stop" : "Start");
        m_upgradeRadio->setText("Upgrade");
        m_restoreRadio->setText("Restore");
        m_demoButton->setText("Demo");
        m_langButton->setText("Language");
        m_exitButton->setText("Exit");
        m_fwCaption->setText("Firmware");
        m_demoCheck->setText("Demo");
        m_tree->setHeaderLabels(QStringList() << "Device List" << "Device Type" << "ID" << "Upgrade Prompt");
        m_failTable->setHorizontalHeaderLabels(QStringList() << "ID" << "Fail");
        m_succTable->setHorizontalHeaderLabels(QStringList() << "ID" << "Success");
        m_successCaption->setText("Success:");
        m_failCaption->setText("Fail:");
        m_totalCaption->setText("Total:");
    }
    if (m_fwVerLabel->text().isEmpty()) {
        m_fwVerLabel->setText("Firmware Ver: 1.0.00");
        m_loaderVerLabel->setText("Loader Ver: 1.01");
        m_chipLabel->setText("Chip: RK3568");
    }
}

QString MainWindow::formatTime(int seconds)
{
    if (seconds < 0)
        seconds = 0;
    return QString("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
}

void MainWindow::resetResults()
{
    m_success = 0;
    m_fail = 0;
    m_failTable->setRowCount(0);
    m_succTable->setRowCount(0);
    m_progress->setValue(0);
    m_led->setGood(true);
    m_keyPort.clear();
    m_keyId.clear();
    m_portKey.clear();
    for (int i = 1; i <= 16; ++i) {
        QTreeWidgetItem *it = m_portItems[i];
        it->setText(0, QString("Port[%1]").arg(i));
        it->setText(1, QString());
        it->setText(2, QString());
        it->setText(3, QString());
        it->setIcon(0, QIcon(drawPortIcon(16, false)));
        for (int c = 0; c < 4; ++c)
            it->setBackground(c, QBrush());
    }
    updateStats();
}

void MainWindow::updateStats()
{
    m_successValue->setText(QString::number(m_success));
    m_failValue->setText(QString::number(m_fail));
    m_totalValue->setText(QString::number(m_success + m_fail));
}

void MainWindow::setPortRow(int port, const QString &type, int id, const QString &prompt,
                            int colorState)
{
    if (port < 1 || port > 16)
        port = 1;
    QTreeWidgetItem *it = m_portItems[port];
    it->setText(0, QString("Port[%1]").arg(port));
    if (!type.isEmpty())
        it->setText(1, type);
    it->setText(2, id > 0 ? QString::number(id) : QString());
    it->setText(3, prompt);

    QBrush bg;
    QColor textColor = Qt::black;
    if (colorState == 1)
        bg = QBrush(QColor(255, 247, 200));
    else if (colorState == 2) {
        bg = QBrush(QColor(20, 235, 20));
    } else if (colorState == 3) {
        bg = QBrush(QColor(255, 80, 80));
        textColor = Qt::white;
    }
    for (int c = 0; c < 4; ++c) {
        it->setBackground(c, bg);
        it->setForeground(c, QBrush(textColor));
    }
    if (colorState == 2)
        it->setIcon(0, QIcon(drawPortIcon(16, true)));
    else if (colorState == 0)
        it->setIcon(0, QIcon(drawPortIcon(16, false)));

    if (colorState == 1 || colorState == 2 || colorState == 3)
        m_tree->scrollToItem(it);
}

void MainWindow::onFirmwareClicked()
{
    QString startDir;
    if (!m_fwPathEdit->text().isEmpty())
        startDir = QFileInfo(m_fwPathEdit->text()).absolutePath();
    const QString file = QFileDialog::getOpenFileName(
        this, "Select Firmware", startDir,
        "Firmware Files (*.img *.bin *.rkfw);;All Files (*)");
    if (file.isEmpty())
        return;

    loadFirmware(file);
}

bool MainWindow::loadFirmware(const QString &file)
{
    RkImage img;
    QString err;
    if (!img.load(file, &err)) {
        QMessageBox::critical(this, "ERROR", "Error:Loading firmware failed!");
        return false;
    }

    m_fwPathEdit->setText(file);
    m_fwPathEdit->setCursorPosition(m_fwPathEdit->text().size());
    m_fwVerLabel->setText(QString("Firmware Ver: %1").arg(img.firmwareVersion));
    m_loaderVerLabel->setText(QString("Loader Ver: %1").arg(img.loaderVersion));
    m_chipLabel->setText(QString("Chip: %1").arg(img.chip));

    resetResults();
    m_running = true;
    m_stopButton->setText(m_chinese ? QString::fromUtf8("停止") : "Stop");
    m_stopButton->setIcon(QIcon(stopIcon(true)));
    m_worker->setMode(m_restoreRadio->isChecked());
    m_worker->setDemo(m_demoCheck->isChecked());
    m_worker->setFirmware(file);
    m_worker->setRunning(true);
    // Select the path text like the Windows tool does after loading.
    m_fwPathEdit->setSelection(0, m_fwPathEdit->text().size());
    return true;
}

void MainWindow::onStopClicked()
{
    if (m_running) {
        m_running = false;
        m_worker->setRunning(false);
        m_stopButton->setText(m_chinese ? QString::fromUtf8("开始") : "Start");
        m_stopButton->setIcon(QIcon(stopIcon(false)));
        m_led->setGood(false);
        m_progress->setValue(0);
    } else {
        m_running = true;
        m_worker->retryFailed();
        m_worker->setRunning(true);
        m_stopButton->setText(m_chinese ? QString::fromUtf8("停止") : "Stop");
        m_stopButton->setIcon(QIcon(stopIcon(true)));
        m_led->setGood(true);
    }
}

void MainWindow::onExitClicked()
{
    close();
}

void MainWindow::onLanguageClicked()
{
    QMenu menu(this);
    QAction *en = menu.addAction("English");
    QAction *zh = menu.addAction(QString::fromUtf8("简体中文"));
    QAction *chosen = menu.exec(m_langButton->mapToGlobal(QPoint(0, m_langButton->height())));
    if (chosen == en)
        applyLanguage(false);
    else if (chosen == zh)
        applyLanguage(true);
}

void MainWindow::onModeToggled()
{
    if (m_worker)
        m_worker->setMode(m_restoreRadio->isChecked());
}

void MainWindow::onDemoButtonClicked()
{
    m_demoCheck->setChecked(!m_demoCheck->isChecked());
}

void MainWindow::onDemoToggled(bool checked)
{
    m_demoCheck->setChecked(checked);
    if (!m_worker)
        return;
    resetResults();
    m_worker->setDemo(checked);
    if (!m_fwPathEdit->text().isEmpty()) {
        m_running = true;
        m_worker->setRunning(true);
        m_stopButton->setText(m_chinese ? QString::fromUtf8("停止") : "Stop");
        m_stopButton->setIcon(QIcon(stopIcon(true)));
    }
}

void MainWindow::onDeviceShown(const QString &key, int id, int port, const QString &usbType,
                               const QString &chip, const QString &devPath)
{
    Q_UNUSED(chip);
    Q_UNUSED(devPath);
    m_keyPort.insert(key, port);
    m_keyId.insert(key, id);
    m_portKey.insert(port, key);
    setPortRow(port, usbType, id, QString(), 1);
}

void MainWindow::onStatusChanged(const QString &key, const QString &text, int percent)
{
    const int port = m_keyPort.value(key, 1);
    const int id = m_keyId.value(key, 0);
    const QString type = m_portItems[port]->text(1);
    int state = 1;
    if (text.contains("OK") || text.contains("Upgrade OK"))
        state = 2;
    else if (text.contains("Fail"))
        state = 3;
    setPortRow(port, type, id, text, state);
    m_progress->setValue(percent);
}

void MainWindow::onResultReady(const QString &key, int id, int port, bool ok, int seconds,
                               const QString &usbType, const QString &msg)
{
    Q_UNUSED(msg);
    const QString timeText = formatTime(seconds);
    if (ok) {
        ++m_success;
        int row = m_succTable->rowCount();
        m_succTable->insertRow(row);
        QTableWidgetItem *idItem = new QTableWidgetItem(QString::number(id));
        QTableWidgetItem *tItem = new QTableWidgetItem(timeText);
        idItem->setTextAlignment(Qt::AlignCenter);
        tItem->setTextAlignment(Qt::AlignCenter);
        idItem->setBackground(QBrush(QColor(20, 235, 20)));
        tItem->setBackground(QBrush(QColor(20, 235, 20)));
        QFont bold("DejaVu Sans", 8, QFont::Bold);
        idItem->setFont(bold);
        tItem->setFont(bold);
        m_succTable->setItem(row, 0, idItem);
        m_succTable->setItem(row, 1, tItem);
        setPortRow(port, usbType, id, "Upgrade OK", 2);
        m_led->setGood(true);
    } else {
        ++m_fail;
        int row = m_failTable->rowCount();
        m_failTable->insertRow(row);
        QTableWidgetItem *idItem = new QTableWidgetItem(QString::number(id));
        QTableWidgetItem *tItem = new QTableWidgetItem(timeText);
        idItem->setTextAlignment(Qt::AlignCenter);
        tItem->setTextAlignment(Qt::AlignCenter);
        idItem->setBackground(QBrush(QColor(255, 90, 90)));
        tItem->setBackground(QBrush(QColor(255, 90, 90)));
        m_failTable->setItem(row, 0, idItem);
        m_failTable->setItem(row, 1, tItem);
        setPortRow(port, usbType, id, "Upgrade Fail", 3);
        m_led->setGood(false);
    }
    updateStats();
}

void MainWindow::onLogLine(const QString &line)
{
    qDebug().noquote() << line;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_worker) {
        m_worker->shutdown();
        if (!m_worker->wait(3000))
            m_worker->terminate();
    }
    event->accept();
}
