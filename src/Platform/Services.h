#pragma once

#include <string>

namespace equilorien::platform {

// OS-facing capabilities are expressed as abstract interfaces so that the
// portable core stays free of platform code. Qt implementations live in the
// desktop module; the defaults below do nothing.

struct Notification {
    std::string title;
    std::string body;
};

class NotificationService {
public:
    virtual ~NotificationService() = default;
    virtual void notify(const Notification& notification) = 0;
};

class SystemTrayService {
public:
    virtual ~SystemTrayService() = default;
    virtual void show() = 0;
    virtual void hide() = 0;
    [[nodiscard]] virtual bool isVisible() const = 0;
};

class ClipboardService {
public:
    virtual ~ClipboardService() = default;
    [[nodiscard]] virtual std::string text() const = 0;
    virtual void setText(std::string text) = 0;
};

class ApplicationLifecycle {
public:
    virtual ~ApplicationLifecycle() = default;
    virtual void requestQuit() = 0;
    [[nodiscard]] virtual bool isQuitRequested() const = 0;
};

class NoopNotificationService final : public NotificationService {
public:
    void notify(const Notification&) override {}
};

class NoopSystemTrayService final : public SystemTrayService {
public:
    void show() override {}
    void hide() override {}
    [[nodiscard]] bool isVisible() const override { return false; }
};

class NoopClipboardService final : public ClipboardService {
public:
    [[nodiscard]] std::string text() const override { return {}; }
    void setText(std::string) override {}
};

class NoopApplicationLifecycle final : public ApplicationLifecycle {
public:
    void requestQuit() override {}
    [[nodiscard]] bool isQuitRequested() const override { return false; }
};

struct PlatformServices {
    NotificationService& notifications;
    SystemTrayService& tray;
    ClipboardService& clipboard;
    ApplicationLifecycle& lifecycle;
};

} // namespace equilorien::platform
