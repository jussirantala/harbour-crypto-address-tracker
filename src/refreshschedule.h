// harbour-crypto-address-tracker, GPL-3.0-or-later. A one-shot timer on CLOCK_BOOTTIME: it counts
// the time the device sleeps but does not wake it, so after a suspend a missed interval fires
// once on resume (never once per missed interval). Falls back to a QTimer if timerfd fails.
#pragma once

#include <QObject>
#include <QTimer>

class QSocketNotifier;

class RefreshSchedule : public QObject
{
    Q_OBJECT
public:
    explicit RefreshSchedule(QObject *parent = nullptr);
    ~RefreshSchedule();

    void arm(int seconds);          // replaces any pending expiry
    void stop();
    bool isArmed() const { return m_armedSeconds > 0; }
    int armedSeconds() const { return m_armedSeconds; }   // the delay of the last arm(), 0 when stopped

signals:
    void due();

private:
    void closeFd();
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QTimer m_fallback;
    int m_armedSeconds = 0;
};
