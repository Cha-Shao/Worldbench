#pragma once

#include <QKeySequence>
#include <QStringList>
#include <array>

// Only the serialized mouse and held-key bindings need special handling.
// Ordinary keyboard commands keep Qt's PortableText representation.
namespace viewportInput {
enum class Gesture { None, Orbit, OrbitCursor, Pan, Dolly, Look };
struct MouseAction {
    const char *id;
    const char *binding;
    Gesture gesture;
};
inline constexpr MouseAction mouseActions[] = {
    {"orbit", "Alt+LeftButton", Gesture::Orbit},
    {"orbitCursor", "Shift+MiddleButton", Gesture::OrbitCursor},
    {"pan", "MiddleButton", Gesture::Pan},
    {"panAlternate", "LeftButton+RightButton", Gesture::Pan},
    {"dolly", "Alt+RightButton", Gesture::Dolly},
    {"look", "RightButton", Gesture::Look},
};
enum Flight { Forward, Backward, Left, Right, Up, Down, Fast, FlightCount };
struct FlightAction {
    const char *id;
    const char *binding;
};
inline constexpr std::array<FlightAction, FlightCount> flightActions{{
    {"flyForward", "W"}, {"flyBackward", "S"}, {"flyLeft", "A"}, {"flyRight", "D"},
    {"flyUp", "E"}, {"flyDown", "Q"}, {"flyFast", "Shift"},
}};
inline bool mouseAction(const QString &id) {
    for (const auto &a : mouseActions)
        if (id == a.id) return true;
    return false;
}
inline bool flightAction(const QString &id) {
    for (const auto &a : flightActions)
        if (id == a.id) return true;
    return false;
}
struct Modifier {
    const char *name;
    Qt::KeyboardModifier flag;
    Qt::Key key;
};
inline constexpr Modifier modifiers[] = {
    {"Meta", Qt::MetaModifier, Qt::Key_Meta}, {"Ctrl", Qt::ControlModifier, Qt::Key_Control},
    {"Alt", Qt::AltModifier, Qt::Key_Alt}, {"Shift", Qt::ShiftModifier, Qt::Key_Shift},
};
struct Button {
    const char *name;
    Qt::MouseButton flag;
};
inline constexpr Button buttons[] = {
    {"LeftButton", Qt::LeftButton}, {"RightButton", Qt::RightButton}, {"MiddleButton", Qt::MiddleButton},
    {"BackButton", Qt::BackButton}, {"ForwardButton", Qt::ForwardButton},
};
inline QString mouseSequence(Qt::MouseButtons pressed, Qt::KeyboardModifiers held) {
    // Keep plain left-click available for selection, sculpting and placement.
    if (!pressed || (pressed == Qt::LeftButton && !held)) return {};
    QStringList parts;
    for (const auto &mod : modifiers)
        if (held.testFlag(mod.flag)) parts << mod.name;
    for (const auto &button : buttons)
        if (pressed.testFlag(button.flag)) parts << button.name;
    return parts.join('+');
}
inline QString parseMouse(const QString &sequence) {
    Qt::KeyboardModifiers held;
    Qt::MouseButtons pressed;
    for (const auto &part : sequence.split('+')) {
        bool found = false;
        for (const auto &mod : modifiers)
            if (part.compare(mod.name, Qt::CaseInsensitive) == 0 && !held.testFlag(mod.flag)) {
                held |= mod.flag;
                found = true;
            }
        for (const auto &button : buttons)
            if (part.compare(button.name, Qt::CaseInsensitive) == 0 && !pressed.testFlag(button.flag)) {
                pressed |= button.flag;
                found = true;
            }
        if (!found) return {};
    }
    return mouseSequence(pressed, held);
}
inline QString normalize(const QString &id, const QString &text) {
    if (text.isEmpty()) return {};
    if (mouseAction(id)) return parseMouse(text);
    if (id == "flyFast")
        for (const auto &mod : modifiers)
            if (!text.compare(mod.name, Qt::CaseInsensitive)) return mod.name;
    const auto sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
    if (sequence.count() != 1 || sequence[0].key() == Qt::Key_unknown ||
        (flightAction(id) && sequence[0].keyboardModifiers() != Qt::NoModifier))
        return {};
    const auto value = sequence.toString(QKeySequence::PortableText);
    return value.compare(text, Qt::CaseInsensitive) == 0 ? value : QString{};
}
inline int flightKey(const QString &binding) {
    if (binding.isEmpty()) return 0;
    for (const auto &mod : modifiers)
        if (binding == mod.name) return mod.key;
    return QKeySequence::fromString(binding, QKeySequence::PortableText)[0].key();
}
} // namespace viewportInput
