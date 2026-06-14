#include "order_detail_dialog.h"
#include "ui_order_detail_dialog.h"

#include "flight_service.h"
#include "reschedule_dialog.h"
#include "checkin_dialog.h"

#include <QGraphicsDropShadowEffect>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

namespace {
QString journeyRoute(const JourneySummary& journey) {
    if (journey.legs.isEmpty()) return {};
    QStringList airports{journey.legs.first().origin.code};
    for (const FlightLeg& leg : journey.legs) airports << leg.destination.code;
    return airports.join(" -> ");
}

QString journeyCodes(const JourneySummary& journey) {
    QStringList codes;
    for (const FlightLeg& leg : journey.legs) codes << leg.code;
    return codes.join(" + ");
}
}

OrderDetailDialog::OrderDetailDialog(
    int journeyId, const UserInfo& user, QWidget *parent)
    : QDialog(parent), ui(new Ui::OrderDetailDialog),
      m_journeyId(journeyId), m_user(user) {
    ui->setupUi(this);
    setWindowFlags(Qt::FramelessWindowHint | Qt::Dialog);
    setAttribute(Qt::WA_TranslucentBackground);
    auto* shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(25);
    shadow->setColor(QColor(0, 0, 0, 50));
    shadow->setOffset(0, 8);
    ui->cardFrame->setGraphicsEffect(shadow);

    connect(ui->btnClose, &QPushButton::clicked, this, &QDialog::reject);
    connect(ui->btnReschedule, &QPushButton::clicked,
            this, &OrderDetailDialog::onRescheduleClicked);
    connect(ui->btnRefund, &QPushButton::clicked,
            this, &OrderDetailDialog::onRefundClicked);
    loadData();
    updateUI();
}

OrderDetailDialog::~OrderDetailDialog() { delete ui; }

void OrderDetailDialog::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        m_dragPosition = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
    }
}

void OrderDetailDialog::mouseMoveEvent(QMouseEvent *event) {
    if (event->buttons() & Qt::LeftButton) {
        move(event->globalPosition().toPoint() - m_dragPosition);
        event->accept();
    }
}

bool OrderDetailDialog::loadData() {
    const QList<JourneySummary> journeys = FlightService::getUserJourneys(m_user.id);
    for (const JourneySummary& journey : journeys) {
        if (journey.id == m_journeyId) {
            m_journey = journey;
            return true;
        }
    }
    return false;
}

void OrderDetailDialog::updateUI() {
    const bool active = m_journey.status == "Paid" ||
                        m_journey.status == "Checked-in";
    ui->lblStatusBig->setText(m_journey.status);
    ui->lblPassengerName->setText(m_journey.passengerName);
    ui->lblFlightCode->setText(journeyCodes(m_journey));
    ui->lblPrice->setText(QString("CNY %1").arg(m_journey.totalPrice, 0, 'f', 2));
    ui->lblSeat->setText(QString("%1 segment(s)").arg(m_journey.segments.size()));
    ui->btnContainer->setVisible(active);
    ui->btnReschedule->setEnabled(active && m_journey.rescheduleCount == 0);

    const QList<QPushButton*> oldCheckInButtons =
        ui->btnContainer->findChildren<QPushButton*>("segmentCheckIn");
    for (QPushButton* button : oldCheckInButtons) delete button;
    if (active && ui->btnContainer->layout()) {
        for (const JourneySegment& segment : m_journey.segments) {
            if (segment.seatRow.has_value() ||
                segment.flight.departure <= QDateTime::currentDateTime()) {
                continue;
            }
            auto* button = new QPushButton(
                QString("Check in %1").arg(segment.flight.code), ui->btnContainer);
            button->setObjectName("segmentCheckIn");
            connect(button, &QPushButton::clicked, this, [this, segment]() {
                CheckInDialog dialog(segment.flight.id, segment.bookingId, this);
                if (dialog.exec() == QDialog::Accepted) {
                    loadData();
                    updateUI();
                    emit orderUpdated();
                }
            });
            ui->btnContainer->layout()->addWidget(button);
        }
    }

    if (!m_journey.legs.isEmpty()) {
        ui->lblOrigin->setText(m_journey.legs.first().origin.code);
        ui->lblDest->setText(m_journey.legs.last().destination.code);
        ui->lblDepTime->setText(
            m_journey.legs.first().departure.toString("MM-dd HH:mm"));
        ui->lblDate->setText(journeyRoute(m_journey));
    }
}

void OrderDetailDialog::onRefundClicked() {
    bool accepted = false;
    const QString password = QInputDialog::getText(
        this, "Confirm refund", "Enter login password",
        QLineEdit::Password, {}, &accepted);
    if (!accepted || password.isEmpty()) return;
    if (!FlightService::verifyPassword(m_user.id, password)) {
        QMessageBox::critical(this, "Refund", "Incorrect password.");
        return;
    }

    const OperationResult result =
        FlightService::refundJourney(m_journeyId, m_user.id);
    if (!result.ok) {
        QMessageBox::critical(this, "Refund failed", result.error);
        return;
    }
    loadData();
    updateUI();
    emit orderUpdated();
}

void OrderDetailDialog::onRescheduleClicked() {
    RescheduleDialog dialog(m_journey, m_user, this);
    if (dialog.exec() == QDialog::Accepted) {
        loadData();
        updateUI();
        emit orderUpdated();
    }
}
