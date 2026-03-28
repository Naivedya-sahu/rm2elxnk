#include <iostream>
#include <vector>
#include <cstddef>
#include <fstream>

#include "../build/rmkit.h"
#include "../shared/string.h"


#include "gesture_parser.h"

auto INFILE = "genie.conf";
using namespace std;
using namespace genie;

class App {
  public:

  vector<input::TouchEvent> touch_events;

  auto handle_key_event(input::SynKeyEvent &key_ev) {
    (void)0; }

  auto run() {

    auto palm_str = getenv("RMKIT_PALM_SIZE");
    if (palm_str != NULL) {
      try { {
        input::TouchEvent::MIN_PALM_SIZE = stoi(palm_str);
        std::cerr << "SET MIN PALM SIZE TO" << ' ' << input::TouchEvent::MIN_PALM_SIZE << std::endl; }
      } catch(...) {}; }

    if (getenv("RMKIT_PALM_DEBUG") != NULL) {
      input::TouchEvent::DEBUG_PALM_SIZE = true; }

    ui::MainLoop::filter_palm_events = true;



    ui::MainLoop::in.unmonitor(ui::MainLoop::in.wacom.fd);

    ui::MainLoop::key_event += PLS_DELEGATE(this->handle_key_event);



    ui::MainLoop::refresh();
    ui::MainLoop::redraw();
    while (true) {
      ui::MainLoop::main();
      ui::MainLoop::redraw();
      ui::MainLoop::read_input();
      ui::MainLoop::handle_gestures(); } } };







auto HAS_GESTURES = false;
auto setup_gestures(App &app, string filename) {
  string line;
  ifstream infile(filename);
  vector<string> lines;

  while (getline(infile, line)) {
    lines.push_back(line); }

  auto gestures = parse_config(lines);
  if (gestures.size() > 0) {
    HAS_GESTURES = true; }
  else {
    std::cerr << "NO GESTURES IN" << ' ' << filename << std::endl;
    return; }

  for (auto g : gestures) {
    ui::MainLoop::gestures.push_back(g); } };

auto read_genie_conf_d(App &app) {
  auto config_dir = "/opt/etc/genie.conf.d/";
  auto filenames = util::lsdir(config_dir);
  sort(filenames.begin(), filenames.end());
  for (auto f : filenames) {
    std::cerr << "READING CONFIG" << ' ' << f << std::endl;
    setup_gestures(app, config_dir + f); } };


int main(int argc, char **argv) {
  App app;

  if (argc > 1) {
    INFILE = argv[1];
    std::cerr << "USING" << ' ' << INFILE << ' ' << "AS CONFIG FILE" << std::endl; }

  setup_gestures(app, INFILE);
  read_genie_conf_d(app);

  if (not HAS_GESTURES) {
    std::cerr << "NO GESTURES FOUND, PLEASE SET SOME UP" << std::endl;
    exit(0); }
  app.run(); };
