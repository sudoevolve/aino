#define AINO_IMPLEMENTATION
#include <aino.hpp>

void draw_installed_ui(aino::Ui& ui) {
    auto owner = ui.state_scope(42);
    auto stack = ui.vbox({12, 12, 280, 200}, 8);
    ui.heading("Installed package", stack.next(32));
    ui.button("Action", stack.next(28), aino::Style().off());
}
