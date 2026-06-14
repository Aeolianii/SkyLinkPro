#include "reschedule_dialog.h"
#include "ui_reschedule_dialog.h"

#include "flight_service.h"

#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

namespace {
QString codes(const JourneyPlan& plan) {
    QStringList values;
    for (const FlightLeg& leg : plan.legs) values << leg.code;
    return values.join(" + ");
}
}

RescheduleDialog::RescheduleDialog(
    const JourneySummary& oldJourney, UserInfo user, QWidget *parent)
    : QDialog(parent), ui(new Ui::RescheduleDialog),
      m_oldJourney(oldJourney), m_user(user) {
    ui->setupUi(this);
    setWindowFlags(Qt::FramelessWindowHint | Qt::Dialog);
    setAttribute(Qt::WA_TranslucentBackground);
    initTableConfig();

    if (!m_oldJourney.legs.isEmpty()) {
        ui->lblRouteInfo->setText(
            m_oldJourney.legs.first().origin.city + " -> " +
            m_oldJourney.legs.last().destination.city);
    }
    ui->dateEdit->setDate(QDate::currentDate());
    connect(ui->btnClose, &QPushButton::clicked, this, &QDialog::reject);
    connect(ui->dateEdit, &QDateEdit::dateChanged, this, &RescheduleDialog::onSearch);
    onSearch();
}

RescheduleDialog::~RescheduleDialog() { delete ui; }

void RescheduleDialog::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        m_dragPosition = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
    }
}

void RescheduleDialog::mouseMoveEvent(QMouseEvent *event) {
    if (event->buttons() & Qt::LeftButton) {
        move(event->globalPosition().toPoint() - m_dragPosition);
        event->accept();
    }
}

void RescheduleDialog::initTableConfig() {
    ui->tableReschedule->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
}

void RescheduleDialog::onSearch() {
    if (m_oldJourney.legs.isEmpty()) return;
    const QList<JourneyPlan> plans = FlightService::searchJourneys(
        m_oldJourney.legs.first().origin.city,
        m_oldJourney.legs.last().destination.city,
        ui->dateEdit->date(), true, JourneySortMode::Recommended);
    ui->tableReschedule->setRowCount(0);

    for (int row = 0; row < plans.size(); ++row) {
        const JourneyPlan plan = plans[row];
        ui->tableReschedule->insertRow(row);
        ui->tableReschedule->setItem(row, 0, new QTableWidgetItem(codes(plan)));
        ui->tableReschedule->setItem(
            row, 1, new QTableWidgetItem(
                        plan.legs.first().departure.toString("MM-dd HH:mm")));
        const double difference = plan.totalPrice - m_oldJourney.totalPrice;
        ui->tableReschedule->setItem(
            row, 2, new QTableWidgetItem(
                        QString("CNY %1 (%2%3)")
                            .arg(plan.totalPrice, 0, 'f', 2)
                            .arg(difference >= 0 ? "+" : "")
                            .arg(difference, 0, 'f', 2)));
        auto* button = new QPushButton("Replace journey");
        connect(button, &QPushButton::clicked, this,
                [this, plan]() { confirmChange(plan); });
        ui->tableReschedule->setCellWidget(row, 3, button);
    }
}

void RescheduleDialog::confirmChange(const JourneyPlan& plan) {
    if (!verifyPassword()) return;
    QList<int> flightIds;
    for (const FlightLeg& leg : plan.legs) flightIds << leg.id;
    const OperationResult result =
        FlightService::rescheduleJourney(m_oldJourney.id, m_user.id, flightIds);
    if (!result.ok) {
        QMessageBox::critical(this, "Reschedule failed", result.error);
        return;
    }
    QMessageBox::information(this, "Rescheduled", "The complete journey was replaced.");
    accept();
}

bool RescheduleDialog::verifyPassword() {
    bool accepted = false;
    const QString password = QInputDialog::getText(
        this, "Security verification", "Enter login password",
        QLineEdit::Password, {}, &accepted);
    return accepted && !password.isEmpty() &&
           FlightService::verifyPassword(m_user.id, password);
}
