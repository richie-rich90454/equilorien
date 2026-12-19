#include "Platform/Services.h"
#include "TestHarness.h"

#include <string>
#include <vector>

using namespace equilorien::platform;

namespace {

class RecordingNotificationService final : public NotificationService {
public:
    void notify(const Notification& notification) override { seen.push_back(notification); }
    std::vector<Notification> seen;
};

} // namespace

TEST(noop_services_accept_calls_without_side_effects)
{
    NoopNotificationService notifications;
    notifications.notify(Notification{"Title", "Body"});

    NoopSystemTrayService tray;
    tray.show();
    EXPECT_FALSE(tray.isVisible());
    tray.hide();

    NoopClipboardService clipboard;
    clipboard.setText("ignored");
    EXPECT_TRUE(clipboard.text().empty());

    NoopApplicationLifecycle lifecycle;
    lifecycle.requestQuit();
    EXPECT_FALSE(lifecycle.isQuitRequested());
}

TEST(notification_interface_can_be_implemented)
{
    RecordingNotificationService notifications;
    NoopSystemTrayService tray;
    NoopClipboardService clipboard;
    NoopApplicationLifecycle lifecycle;
    PlatformServices services{notifications, tray, clipboard, lifecycle};

    services.notifications.notify(Notification{"Title", "Body"});
    EXPECT_EQ(notifications.seen.size(), std::size_t{1});
    if (!notifications.seen.empty()) {
        EXPECT_EQ(notifications.seen.front().title, std::string("Title"));
    }
}
