#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace rddragon {
enum class Action {
    None,
    CancelPicker,
    List,
    Import,
    Choose,
    Variant,
    Activate,
    Disable,
    Undo,
    Cancel,
    Previous,
    Next,
    Close,
    AskRestart,
    ConfirmRestart,
    Back
};
struct Command {
    Action action = Action::None;
    std::size_t index = 0;
};
enum class TextRole { Body, Heading, Section, Active, Inactive, Pending };
struct Row {
    std::string caption;
    Command command;
    TextRole role;
    bool selected = false;
};
struct Panel {
    bool open = false;
    std::vector<Row> rows;
    Command queued;
};
extern Panel panel;
void setupView(float scale);
void drawView(Panel &window, float menuHeight);
bool connectPanel(void *window);
bool renderPanel(void *display, void *surface);
void closePanel();
bool bindGL();
void renderDrawData();
} // namespace rddragon
