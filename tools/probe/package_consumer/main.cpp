// Compile against the installed declarations, not the source-tree implementation.
#include <aino.hpp>

void draw_installed_ui(aino::Ui& ui);

int main() {
    aino::Ui ui;
    ui.begin_frame(320, 240, .016f, 1);
    draw_installed_ui(ui);
    ui.end_frame();
    return ui.width() == 320 ? 0 : 1;
}
