#include <iostream>
#include <memory>
#include <vector>
using namespace std;
#include "../build/rmkit.h"
#include "../shared/string.h"

#include "shapes.h"
#include <sys/types.h>
#include <sys/wait.h>

pid_t _pid;

class AppBackground: public ui::Widget {
  public:
  int byte_size;
  framebuffer::VirtualFB *vfb = NULL;

  AppBackground(int x, int y, int w, int h): ui::Widget(x, y, w, h) {
    this->byte_size = w*h*sizeof(remarkable_color);

    auto structuredArgs_0 = fb->get_display_size();    auto fw = get<0>(structuredArgs_0);    auto fh = get<1>(structuredArgs_0);
    vfb = new framebuffer::VirtualFB(fw, fh);
    vfb->clear_screen();
    vfb->fbmem = (remarkable_color*) memcpy(vfb->fbmem, fb->fbmem, this->byte_size); }

  void render() {
    if (rm2fb::IN_RM2FB_SHIM) {
      fb->waveform_mode = WAVEFORM_MODE_GC16; }
    else {
      fb->waveform_mode = WAVEFORM_MODE_AUTO; }

    memcpy(fb->fbmem, vfb->fbmem, this->byte_size);

    fb->perform_redraw(true);
    fb->dirty = 1; } };


class SettingsDialog: public ui::InfoDialog {
  public:
  ui::ToggleButton* snap_enabled;
  ui::ToggleButton* rows_header_enabled;
  ui::ToggleButton* columns_header_enabled;
  ui::RangeInput* snap_range;
  ui::RangeInput* rows_range;
  ui::RangeInput* columns_range;

  SettingsDialog(int x, int y, int w, int h): ui::InfoDialog(x, y, w, h) {
    this->set_title(string("Settings"));
    this->contentWidget = new ui::Text(0, 0, 20, 50, ""); }

  void save_settings() {
    std::cerr << "SAVING SETTINGS" << std::endl;
    shape::Shape::set_snapping(this->snap_range->get_value());
    shape::Shape::snap_enabled = this->snap_enabled->toggled;
    shape::Shape::rows_header_enabled = this->rows_header_enabled->toggled;
    shape::Shape::columns_header_enabled = this->columns_header_enabled->toggled;
    shape::Shape::rows = this->rows_range->get_value();
    shape::Shape::columns = this->columns_range->get_value(); }

  void on_button_selected(string text) {
    this->hide();
    this->save_settings(); }



  void build_dialog() {
    ui::InfoDialog::build_dialog();

    this->on_hide = this->scene->on_hide;
    this->scene->on_hide += PLS_LAMBDA(auto &visible) { {
      this->hide();
      this->save_settings(); }
    };

    auto a_layout = ui::VerticalLayout(this->x, this->y+50, this->w, this->h-100, this->scene);
    auto left = 20;

    auto snap_section_label = new ui::Text(left, 0, this->w - 2*left, 50, "Snapping");
    snap_section_label->set_style(ui::Stylesheet()       .valign_bottom()       .justify_center()       .underline());

    this->snap_enabled = new ui::ToggleButton(left, 0, this->w - 2*left, 50, "Enabled");
    this->snap_enabled->set_style(ui::Stylesheet()       .valign_middle()       .justify_left());

    auto snap_range_label = new ui::Text(left, 0, this->w - 2*left, 50, "Snap grid (mm)");
    snap_range_label->set_style(ui::Stylesheet()       .valign_bottom()       .justify_left());
    this->snap_range = new ui::RangeInput(left, 0, this->w - 2*left, 50);
    snap_range->set_range(1, 10);

    auto table_label = new ui::Text(left, 0, this->w - 2*left, 50, "Table");
    table_label->set_style(ui::Stylesheet()       .valign_bottom()       .justify_center()       .underline());

    auto rows_label = new ui::Text(left, 0, this->w - 2*left, 50, "Rows");
    rows_label->set_style(ui::Stylesheet()       .valign_bottom()       .justify_left());
    this->rows_range = new ui::RangeInput(left, 0, this->w - 2*left, 50);
    rows_range->set_range(1, 10);

    this->rows_header_enabled = new ui::ToggleButton(left, 0, this->w - 2*left, 50, "Header Enabled");
    this->rows_header_enabled->set_style(ui::Stylesheet()       .valign_middle()       .justify_left());

    auto columns_label = new ui::Text(left, 0, this->w - 2*left, 50, "Columns");
    columns_label->set_style(ui::Stylesheet()       .valign_bottom()       .justify_left());
    this->columns_range = new ui::RangeInput(left, 0, this->w - 2*left, 50);
    columns_range->set_range(1, 10);

    this->columns_header_enabled = new ui::ToggleButton(left, 0, this->w - 2*left, 50, "Header Enabled");
    this->columns_header_enabled->set_style(ui::Stylesheet()       .valign_middle()       .justify_left());

    a_layout.pack_start(snap_section_label);
    a_layout.pack_start(snap_enabled);
    a_layout.pack_start(snap_range_label);
    a_layout.pack_start(snap_range);
    a_layout.pack_start(table_label);
    a_layout.pack_start(rows_label);
    a_layout.pack_start(rows_header_enabled);
    a_layout.pack_start(rows_range);
    a_layout.pack_start(columns_label);
    a_layout.pack_start(columns_header_enabled);
    a_layout.pack_start(columns_range); } };



class App {
  public:
  AppBackground* app_bg;
  SettingsDialog *settings;

  shared_ptr<framebuffer::FB> fb;
  App() {
    fb = framebuffer::get();
    auto structuredArgs_1 = fb->get_display_size();    auto w = get<0>(structuredArgs_1);    auto h = get<1>(structuredArgs_1);

    fb->dither = framebuffer::DITHER::BAYER_2;
    fb->waveform_mode = WAVEFORM_MODE_DU;

    auto scene = ui::make_scene();
    ui::MainLoop::set_scene(scene);
    app_bg = new AppBackground(0, 0, w, h);
    scene->add(app_bg);

    settings = new SettingsDialog(0, 0, 400,  650);

    auto style = ui::Stylesheet() .valign(ui::Style::VALIGN::MIDDLE) .justify(ui::Style::JUSTIFY::CENTER);

    auto h_layout = ui::HorizontalLayout(0, h-60, w, 50, scene);

    auto no_button = new ui::Button(0, 0, 200, 50, "cancel");
    auto ok_button = new ui::Button(0, 0, 200, 50, "ok");
    auto settings_btn = new ui::Button(0, 0, 200, 50, "settings");

    h_layout.pack_start(settings_btn);
    h_layout.pack_end(ok_button);
    h_layout.pack_end(no_button);

    auto shape_dropdown = new ui::TextDropdown(0, 0, 250, 50, "add");
    shape_dropdown->dir = ui::DropdownButton::DIRECTION::UP;


    shape_dropdown->add_section("add shape")->add_options({       "line",       "v. line",       "h. line",       "rect",       "circle",       "bezier",       "table"});

    h_layout.pack_center(shape_dropdown);

    no_button->set_style(style);
    ok_button->set_style(style);
    no_button->mouse.click += PLS_LAMBDA(auto &ev) { {
      this->cleanup();
      exit(0); }
    };

    settings_btn->mouse.click += PLS_LAMBDA(auto &ev) { {
      settings->show(); }
    };

    ok_button->mouse.click += PLS_LAMBDA(auto &ev) { {
      this->cleanup();

      ui::MainLoop::in.touch.lock();

      auto shape_strs = vector<string>{};
      for (auto sh : shape::to_draw) {
        auto str = sh->to_lamp();
        auto cmd = "echo '"+ str + "' | /opt/bin/lamp";
        std::cerr << "RUNNING" << ' ' << cmd << std::endl;
        auto _ = system("sleep 0.1");
        _ = system(cmd.c_str()); }
      auto _ = system("sleep 0.5");

      ui::MainLoop::in.ungrab();
      exit(0); }
    };


    shape_dropdown->events.selected += PLS_LAMBDA(int i) { {
      auto val = shape_dropdown->options[i]->name;
      auto r = 100;
      if (val == "circle") {
        auto s = new shape::Circle(w/2-r/2, h/2-r/2, r, r, scene); }
      if (val == "h. line") {
        auto s = new shape::HLine(w/2-r/2, h/2-r/2, r, r, scene); }
      if (val == "v. line") {
        auto s = new shape::VLine(w/2-r/2, h/2-r/2, r, r, scene); }
      if (val == "line") {
        auto s = new shape::Line(w/2-r/2, h/2-r/2, r, r, scene); }
      if (val == "rect") {
        auto s = new shape::Rectangle(w/2-r/2, h/2-r/2, r, r, scene); }
      if (val == "bezier") {
        r = 300;
        auto s = new shape::Bezier(w/2-r/2, h/2-r/2, r, r, scene); }
      if (val == "table") {
        auto s = new shape::Table(w/2-r/2, h/2-r/2, r, r, scene); } }
    }; }

  void redraw(bool skip_shape=false) {
    app_bg->render(); }

  void redraw(input::SynMotionEvent &ev) {
    redraw(false); }

  void cleanup() {
    std::cerr << "CLEANING UP" << ' ' << _pid << std::endl;
    ui::MainLoop::in.ungrab();
    app_bg->render(); }

  void run() {
    ui::MainLoop::in.grab();
    ui::MainLoop::refresh();

    ui::MainLoop::redraw();
    while (true) {
      ui::MainLoop::main();
      ui::MainLoop::redraw();
      ui::MainLoop::read_input(); } } };

App app;
auto did_clean = false;
void cleanup() {
  if (did_clean) {
    return; }
  did_clean = true;

  app.cleanup();
  exit(0); };

void catch_sigint(int) {
  std::cerr << "CAUGHT SIGINT" << ' ' << _pid << std::endl;
  cleanup(); };

int main() {
  signal(SIGINT, catch_sigint);



  _pid = fork();
  if (_pid) {
    wait(NULL);
    ui::MainLoop::in.ungrab(); }
  else {
    app.run(); }; };
