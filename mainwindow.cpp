#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "city_selector.h"
#include "flight_service.h"
#include "order_detail_dialog.h"
#include "passenger_confirm_dialog.h"

#include <QBoxLayout>
#include <QDate>
#include <QGraphicsDropShadowEffect>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QToolButton>
#include <QUuid>

namespace {
JourneySortMode selectedSortMode(const QComboBox* combo) {
    if (!combo || combo->currentIndex() == 0) return JourneySortMode::Recommended;
    if (combo->currentIndex() == 1) return JourneySortMode::LowestPrice;
    return JourneySortMode::ShortestDuration;
}

QString citySearchName(QString name) {
    const QStringList suffixes{"特别行政区", "市"};
    for (const QString& suffix : suffixes) {
        if (name.endsWith(suffix)) {
            name.chop(suffix.size());
            break;
        }
    }
    return name;
}

QString routeText(const JourneyPlan& plan) {
    if (plan.legs.isEmpty()) return {};
    QStringList airports{plan.legs.first().origin.code};
    for (const FlightLeg& leg : plan.legs) airports << leg.destination.code;
    return airports.join(" -> ");
}

QString flightCodes(const JourneyPlan& plan) {
    QStringList codes;
    for (const FlightLeg& leg : plan.legs) codes << leg.code;
    return codes.join(" + ");
}
}

MainWindow::MainWindow(const UserInfo& user, QWidget *parent)
    : QMainWindow(parent), ui(new Ui::MainWindow), m_user(user) {
    ui->setupUi(this);
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowSystemMenuHint);
    setAttribute(Qt::WA_TranslucentBackground);
    initUI();
    setupConnections();
    m_navGroup->button(0)->click();
    ui->dateEdit->setDate(QDate::currentDate());
    initHotRecommendations();
}

MainWindow::~MainWindow() { delete ui; }

void MainWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        m_dragPosition = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
    }
}

void MainWindow::mouseMoveEvent(QMouseEvent *event) {
    if (event->buttons() & Qt::LeftButton) {
        move(event->globalPosition().toPoint() - m_dragPosition);
        event->accept();
    }
}

void MainWindow::initUI() {
    auto* shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(25);
    shadow->setColor(QColor(0, 0, 0, 60));
    shadow->setOffset(0, 8);
    ui->containerMain->setGraphicsEffect(shadow);
    ui->lblWelcome->setText(QString("Welcome, %1").arg(m_user.realName));
    updateBalanceUI();

    m_navGroup = new QButtonGroup(this);
    m_navGroup->setExclusive(true);
    m_navGroup->addButton(ui->btnNavSearch, 0);
    m_navGroup->addButton(ui->btnNavOrder, 1);
    m_navGroup->addButton(ui->btnNavStatus, 2);

    m_recLayout = new QHBoxLayout(ui->recommendContainer);
    m_recLayout->setSpacing(20);
    m_recLayout->setContentsMargins(0, 0, 0, 0);
    m_dateBarLayout = new QHBoxLayout(ui->dateBarContainer);
    m_dateBarLayout->setContentsMargins(0, 0, 0, 0);

    m_sortCombo = new QComboBox(this);
    m_sortCombo->addItems({"Recommended", "Lowest price", "Shortest duration"});
    m_sortCombo->setToolTip("Journey sorting");
    if (auto* layout = qobject_cast<QBoxLayout*>(ui->chkTransit->parentWidget()->layout())) {
        layout->addWidget(m_sortCombo);
    }

    ui->tableFlightList->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->tableFlightList->setColumnHidden(0, true);
    ui->tableOrder->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->tableStatus->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->tableStatus->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    ui->tableFlightList->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    ui->tableOrder->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
}

void MainWindow::setupConnections() {
    connect(ui->btnMin, &QPushButton::clicked, this, &QMainWindow::showMinimized);
    connect(ui->btnClose, &QPushButton::clicked, this, &QMainWindow::close);
    connect(m_navGroup, &QButtonGroup::idClicked, this, &MainWindow::onNavClicked);
    connect(ui->leOrigin, &QLineEdit::selectionChanged, this, &MainWindow::onSelectOrigin);
    connect(ui->btnSelectOrigin, &QPushButton::clicked, this, &MainWindow::onSelectOrigin);
    connect(ui->leDest, &QLineEdit::selectionChanged, this, &MainWindow::onSelectDest);
    connect(ui->btnSelectDest, &QPushButton::clicked, this, &MainWindow::onSelectDest);
    connect(ui->btnSwapCity, &QPushButton::clicked, this, &MainWindow::onSwapCity);
    connect(ui->btnDoSearch, &QPushButton::clicked, this, &MainWindow::onSearchFlights);
    connect(ui->btnBackToSearch, &QPushButton::clicked, this, &MainWindow::onBackToSearch);
    connect(ui->btnRefreshOrder, &QPushButton::clicked, this, &MainWindow::loadOrderList);
    connect(ui->btnStatusSearch, &QPushButton::clicked, this, &MainWindow::onSearchStatus);
    connect(ui->leStatusSearch, &QLineEdit::returnPressed, this, &MainWindow::onSearchStatus);
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, [this]() {
        if (ui->searchStack->currentIndex() == 1) onSearchFlights();
    });
}

void MainWindow::onNavClicked(int index) {
    ui->mainStack->setCurrentIndex(index);
    if (index == 1) loadOrderList();
    if (index == 2) onSearchStatus();
}

void MainWindow::onBackToSearch() { ui->searchStack->setCurrentIndex(0); }

void MainWindow::updateBalanceUI() {
    ui->lblUserBalance->setText(
        QString("%1\nBalance: CNY %2")
            .arg(m_user.realName)
            .arg(QString::number(m_user.balance, 'f', 2)));
}

void MainWindow::onSelectOrigin() {
    CitySelector dialog(this);
    if (dialog.exec()) ui->leOrigin->setText(dialog.getSelectedCity());
}

void MainWindow::onSelectDest() {
    CitySelector dialog(this);
    if (dialog.exec()) ui->leDest->setText(dialog.getSelectedCity());
}

void MainWindow::onSwapCity() {
    const QString origin = ui->leOrigin->text();
    ui->leOrigin->setText(ui->leDest->text());
    ui->leDest->setText(origin);
}

void MainWindow::initHotRecommendations() {
    const QList<QVariantMap> recommendations = FlightService::getHotRecommendations();
    for (const QVariantMap& item : recommendations) {
        auto* card = new QFrame;
        card->setFixedSize(260, 150);
        card->setStyleSheet("QFrame { background: white; border-radius: 12px; "
                            "border: 1px solid #EDF2F7; }");
        auto* layout = new QVBoxLayout(card);
        auto* route = new QLabel(item["origin"].toString() + " -> " +
                                 item["destination"].toString());
        auto* price = new QLabel("CNY " + item["price"].toString());
        auto* search = new QPushButton("Search route");
        route->setAlignment(Qt::AlignCenter);
        price->setAlignment(Qt::AlignCenter);
        const QString origin = item["origin"].toString();
        const QString destination = item["destination"].toString();
        const QDate date = item["dep_time"].toDateTime().date();
        connect(search, &QPushButton::clicked, this, [this, origin, destination, date]() {
            ui->leOrigin->setText(origin);
            ui->leDest->setText(destination);
            ui->dateEdit->setDate(date);
            onSearchFlights();
        });
        layout->addWidget(route);
        layout->addWidget(price);
        layout->addWidget(search);
        m_recLayout->addWidget(card);
    }
    m_recLayout->addStretch();
}

void MainWindow::onSearchFlights() {
    const QString from = citySearchName(ui->leOrigin->text().trimmed());
    const QString to = citySearchName(ui->leDest->text().trimmed());
    if (from.isEmpty() || to.isEmpty()) {
        QMessageBox::warning(this, "Search", "Select origin and destination cities.");
        return;
    }
    ui->searchStack->setCurrentIndex(1);
    loadFlightList(from, to, ui->dateEdit->date(), ui->chkTransit->isChecked());
}

void MainWindow::loadFlightList(
    QString from, QString to, const QDate& date, bool allowTransit) {
    updateDateBar(from, to, date);
    const QList<JourneyPlan> plans = FlightService::searchJourneys(
        from, to, date, allowTransit, selectedSortMode(m_sortCombo));
    ui->tableFlightList->setRowCount(0);

    for (int row = 0; row < plans.size(); ++row) {
        const JourneyPlan plan = plans[row];
        ui->tableFlightList->insertRow(row);
        ui->tableFlightList->setRowHeight(row, 88);
        auto item = [](const QString& text) {
            auto* value = new QTableWidgetItem(text);
            value->setTextAlignment(Qt::AlignCenter);
            return value;
        };
        ui->tableFlightList->setItem(row, 0, item(QString::number(row)));
        ui->tableFlightList->setItem(row, 1, item(flightCodes(plan)));
        ui->tableFlightList->setItem(
            row, 2, item(QString("%1 -> %2\n%3h %4m")
                             .arg(plan.legs.first().departure.toString("MM-dd HH:mm"))
                             .arg(plan.legs.last().arrival.toString("MM-dd HH:mm"))
                             .arg(plan.totalDurationMinutes / 60)
                             .arg(plan.totalDurationMinutes % 60)));
        ui->tableFlightList->setItem(
            row, 3, item(routeText(plan) +
                         QString("\n%1 segment(s), %2 transfer(s)")
                             .arg(plan.legs.size())
                             .arg(plan.transferCount)));
        QStringList models;
        for (const FlightLeg& leg : plan.legs) models << leg.model;
        ui->tableFlightList->setItem(row, 4, item(models.join(" / ")));
        ui->tableFlightList->setItem(
            row, 5, item(QString("CNY %1").arg(plan.totalPrice, 0, 'f', 2)));

        auto* container = new QWidget;
        auto* layout = new QHBoxLayout(container);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* button = new QPushButton("Book journey");
        button->setEnabled(plan.legs.first().departure > QDateTime::currentDateTime());
        connect(button, &QPushButton::clicked, this,
                [this, plan]() { onPreBookClicked(plan); });
        layout->addWidget(button);
        ui->tableFlightList->setCellWidget(row, 6, container);
    }
}

void MainWindow::updateDateBar(
    QString from, QString to, const QDate& centerDate) {
    QLayoutItem* oldItem;
    while ((oldItem = m_dateBarLayout->takeAt(0)) != nullptr) {
        delete oldItem->widget();
        delete oldItem;
    }
    for (int offset = -3; offset <= 3; ++offset) {
        const QDate date = centerDate.addDays(offset);
        const QList<JourneyPlan> plans = FlightService::searchJourneys(
            from, to, date, true, JourneySortMode::LowestPrice);
        const double minPrice = plans.isEmpty() ? 0.0 : plans.first().totalPrice;
        auto* button = new QToolButton;
        button->setText(QString("%1\n%2")
                            .arg(date.toString("MM-dd"))
                            .arg(minPrice > 0 ? QString("CNY %1").arg(minPrice) : "--"));
        connect(button, &QToolButton::clicked, this, [this, date]() {
            ui->dateEdit->setDate(date);
            onSearchFlights();
        });
        m_dateBarLayout->addWidget(button);
    }
}

void MainWindow::onPreBookClicked(const JourneyPlan& plan) {
    const QString preview = flightCodes(plan);
    PassengerConfirmDialog dialog(m_user, preview, this);
    if (dialog.exec() != QDialog::Accepted) return;

    BookingRequest request;
    request.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.userId = m_user.id;
    request.passengerId = dialog.getPassengerId();
    request.passengerName = dialog.getPassengerName();
    for (const FlightLeg& leg : plan.legs) request.flightIds.append(leg.id);

    const OperationResult result = FlightService::bookJourney(request);
    if (!result.ok) {
        QMessageBox::critical(this, "Booking failed", result.error);
        return;
    }
    m_user.balance -= result.chargedAmount;
    updateBalanceUI();
    QMessageBox::information(this, "Booked",
                             "Journey booked as " + result.journeyNumber);
    ui->btnNavOrder->click();
}

void MainWindow::loadOrderList() {
    const QList<JourneySummary> journeys = FlightService::getUserJourneys(m_user.id);
    ui->tableOrder->setRowCount(0);
    for (int row = 0; row < journeys.size(); ++row) {
        const JourneySummary journey = journeys[row];
        if (journey.legs.isEmpty()) continue;
        ui->tableOrder->insertRow(row);
        ui->tableOrder->setRowHeight(row, 70);
        auto item = [](const QString& text) {
            auto* value = new QTableWidgetItem(text);
            value->setTextAlignment(Qt::AlignCenter);
            return value;
        };
        QStringList codes;
        QStringList airports{journey.legs.first().origin.code};
        for (const FlightLeg& leg : journey.legs) {
            codes << leg.code;
            airports << leg.destination.code;
        }
        ui->tableOrder->setItem(row, 0, item(journey.journeyNumber));
        ui->tableOrder->setItem(row, 1, item(journey.passengerName));
        ui->tableOrder->setItem(row, 2, item(codes.join(" + ")));
        ui->tableOrder->setItem(row, 3, item(airports.join(" -> ")));
        ui->tableOrder->setItem(
            row, 4, item(journey.legs.first().departure.toString("MM-dd HH:mm")));
        ui->tableOrder->setItem(
            row, 5, item(QString("%1 segment(s)").arg(journey.legs.size())));
        ui->tableOrder->setItem(
            row, 6, item(QString("CNY %1").arg(journey.totalPrice, 0, 'f', 2)));
        ui->tableOrder->setItem(row, 7, item(journey.status));

        auto* container = new QWidget;
        auto* layout = new QHBoxLayout(container);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* details = new QPushButton("Details");
        connect(details, &QPushButton::clicked, this, [this, journey]() {
            OrderDetailDialog dialog(journey.id, m_user, this);
            connect(&dialog, &OrderDetailDialog::orderUpdated,
                    this, &MainWindow::loadOrderList);
            dialog.exec();
        });
        layout->addWidget(details);
        ui->tableOrder->setCellWidget(row, 8, container);
    }
}

void MainWindow::onSearchStatus() {
    const QList<QVariantMap> values =
        FlightService::getFlightStatus(ui->leStatusSearch->text().trimmed());
    ui->tableStatus->setRowCount(0);
    for (int row = 0; row < values.size(); ++row) {
        const QVariantMap value = values[row];
        ui->tableStatus->insertRow(row);
        auto item = [](const QString& text) {
            auto* result = new QTableWidgetItem(text);
            result->setTextAlignment(Qt::AlignCenter);
            return result;
        };
        ui->tableStatus->setItem(row, 0, item(value["flight_code"].toString()));
        ui->tableStatus->setItem(row, 1, item(value["route"].toString()));
        ui->tableStatus->setItem(
            row, 2, item(value["dep_time"].toDateTime().toString("MM-dd HH:mm")));
        ui->tableStatus->setItem(
            row, 3, item(value["arr_time"].toDateTime().toString("MM-dd HH:mm")));
        ui->tableStatus->setItem(row, 4, item(value["status"].toString()));
    }
}
