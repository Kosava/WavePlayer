#pragma once
class QWidget;

namespace Frameless {
bool wayland();
void install(QWidget *window, QWidget *dragArea, bool resizable);
}
