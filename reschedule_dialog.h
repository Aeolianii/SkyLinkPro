#ifndef RESCHEDULE_DIALOG_H
#define RESCHEDULE_DIALOG_H

#include <QDialog>
#include <QMouseEvent>
#include <QPoint>

#include "db_conn.h"
#include "journey_models.h"

namespace Ui {
class RescheduleDialog;
}

class RescheduleDialog : public QDialog {
    Q_OBJECT

public:
    RescheduleDialog(const JourneySummary& oldJourney, UserInfo user,
                     QWidget *parent = nullptr);
    ~RescheduleDialog();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private slots:
    void onSearch();

private:
    Ui::RescheduleDialog *ui;
    JourneySummary m_oldJourney;
    UserInfo m_user;
    QPoint m_dragPosition;

    void initTableConfig();
    void confirmChange(const JourneyPlan& plan);
    bool verifyPassword();
};

#endif
