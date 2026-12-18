// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include "refreshschedule.h"

#include <QSocketNotifier>
#include <cerrno>
#include <cstdint>
#include <sys/timerfd.h>
#include <unistd.h>

RefreshSchedule::RefreshSchedule(QObject *parent)
    : QObject(parent)
{
    m_fallback.setSingleShot(true);
    connect(&m_fallback, &QTimer::timeout, this, [this]() {
        m_armedSeconds = 0;
        emit due();
    });
}

RefreshSchedule::~RefreshSchedule()
{
    closeFd();
}

void RefreshSchedule::closeFd()
{
    if (m_notifier) {
        m_notifier->setEnabled(false);
        delete m_notifier;
        m_notifier = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
}

void RefreshSchedule::arm(int seconds)
{
    stop();
    if (seconds <= 0)
        return;
    m_fd = ::timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC | TFD_NONBLOCK);
    if (m_fd >= 0) {
        itimerspec spec = {};
        spec.it_value.tv_sec = seconds;     // one shot: the owner arms again when the work is done
        if (::timerfd_settime(m_fd, 0, &spec, nullptr) == 0) {
            m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
            connect(m_notifier, &QSocketNotifier::activated, this, [this](int fd) {
                std::uint64_t expirations = 0;
                ssize_t n;
                do {
                    n = ::read(fd, &expirations, sizeof(expirations));
                } while (n < 0 && errno == EINTR);
                if (n == ssize_t(sizeof(expirations))) {
                    closeFd();
                    m_armedSeconds = 0;
                    emit due();
                }
            });
            m_armedSeconds = seconds;
            return;
        }
        closeFd();
    }
    m_fallback.start(seconds * 1000);
    m_armedSeconds = seconds;
}

void RefreshSchedule::stop()
{
    closeFd();
    m_fallback.stop();
    m_armedSeconds = 0;
}
