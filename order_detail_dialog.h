#ifndef ORDER_DETAIL_DIALOG_H
#define ORDER_DETAIL_DIALOG_H

#include <QDialog>
#include <QMouseEvent>
#include <QPoint>

#include "db_conn.h"
#include "journey_models.h"

namespace Ui {
class OrderDetailDialog;
}

class OrderDetailDialog : public QDialog {
    Q_OBJECT

public:
    explicit OrderDetailDialog(int journeyId, const UserInfo& user,
                               QWidget *parent = nullptr);
    ~OrderDetailDialog();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

signals:
    void orderUpdated();

private slots:
    void onRefundClicked();
    void onRescheduleClicked();

private:
    Ui::OrderDetailDialog *ui;
    int m_journeyId;
    UserInfo m_user;
    JourneySummary m_journey;
    QPoint m_dragPosition;

    bool loadData();
    void updateUI();
};

#endif
