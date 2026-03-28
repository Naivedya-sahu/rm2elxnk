#ifndef GESTURE_PARSER_CPY_H
#define GESTURE_PARSER_CPY_H
#include <iostream>
#include <vector>
using namespace std;
using input::Gesture;
using input::SwipeGesture;
using input::TapGesture;

namespace genie {

  struct GestureConfigData {
    string command = "";
    string gesture = "";
    string fingers = "";
    string zone = "";
    string direction = "";
    string duration = "";
    string min_events = "";
    string distance = ""; }
  ;

  void run_command(string command) {
    std::cerr << "RUNNING COMMAND" << ' ' << command << std::endl;
    string cmd = command + "&";
    auto c_str = cmd.c_str();
    auto _ = system(c_str);

    ui::TaskQueue::add_task([=]() { {
      usleep(1e3 * 50);
      ui::MainLoop::reset_gestures(); }
    }); }

  input::SwipeGesture* build_swipe_gesture(GestureConfigData gcd) {
    auto fb = framebuffer::get();
    auto structuredArgs_0 = fb->get_display_size();    auto fw = get<0>(structuredArgs_0);    auto fh = get<1>(structuredArgs_0);
    auto g = new input::SwipeGesture();
    if (gcd.fingers != "") {
      g->fingers = atoi(gcd.fingers.c_str()); }
    if (gcd.zone != "") {
      auto tokens = str_utils::split(gcd.zone, ' ');
      if (tokens.size() != 4) {
        std::cerr << "ZONE MUST BE 4 FLOATS" << ' ' << gcd.zone << std::endl; }

      else {
        auto x1 = int(atof((const char*) tokens[0].c_str()) * fw);
        auto y1 = int(atof((const char*) tokens[1].c_str()) * fh);
        auto x2 = int(atof((const char*) tokens[2].c_str()) * fw);
        auto y2 = int(atof((const char*) tokens[3].c_str()) * fh);

        g->set_coordinates(x1, y1, x2, y2); } }

    if (gcd.direction == "left") {
      g->direction = {-1, 0}; }
    if (gcd.direction == "right") {
      g->direction = {1, 0}; }
    if (gcd.direction == "up") {
      g->direction = {0, -1}; }
    if (gcd.direction == "down") {
      g->direction = {0, 1}; }

    if (gcd.distance != "") {
      g->distance = atof(gcd.distance.c_str()); }

    if (gcd.min_events != "") {
      g->min_events = atof(gcd.min_events.c_str()); }

    g->events.activate += PLS_LAMBDA(auto d) { {
      if (gcd.command == "") {
        return; }

      run_command(gcd.command); }

    };

    std::cerr << "ADDED SWIPE GESTURE:" << std::endl;
    std::cerr << "  command:" << ' ' << gcd.command << std::endl;
    std::cerr << "  gesture:" << ' ' << gcd.gesture << std::endl;
    std::cerr << "  fingers:" << ' ' << gcd.fingers << std::endl;
    std::cerr << "  min_events:" << ' ' << gcd.min_events << std::endl;
    std::cerr << "  zone:" << ' ' << g->zone.x1 << ' ' << g->zone.y1 << ' ' << g->zone.x2 << ' ' << g->zone.y2 << std::endl;
    std::cerr << "  direction:" << ' ' << gcd.direction << std::endl;
    std::cerr << "  distance:" << ' ' << gcd.distance << std::endl;
    return g; }

  input::TapGesture* build_tap_gesture(GestureConfigData gcd) {
    auto fb = framebuffer::get();
    auto structuredArgs_1 = fb->get_display_size();    auto fw = get<0>(structuredArgs_1);    auto fh = get<1>(structuredArgs_1);
    auto g = new input::TapGesture();
    if (gcd.fingers != "") {
      g->fingers = atoi(gcd.fingers.c_str()); }

    if (gcd.duration != "") {
      g->duration = atof(gcd.duration.c_str()); }

    if (gcd.zone != "") {
      auto tokens = str_utils::split(gcd.zone, ' ');
      if (tokens.size() != 4) {
        std::cerr << "ZONE MUST BE 4 FLOATS" << ' ' << gcd.zone << std::endl; }

      else {
        auto x1 = int(atof((const char*) tokens[0].c_str()) * fw);
        auto y1 = int(atof((const char*) tokens[1].c_str()) * fh);
        auto x2 = int(atof((const char*) tokens[2].c_str()) * fw);
        auto y2 = int(atof((const char*) tokens[3].c_str()) * fh);

        g->set_coordinates(x1, y1, x2, y2); } }

    g->events.activate += PLS_LAMBDA(auto d) { {
      if (gcd.command == "") {
        return; }

      run_command(gcd.command); }
    };

    std::cerr << "ADDED TAP GESTURE:" << std::endl;
    std::cerr << "  command:" << ' ' << gcd.command << std::endl;
    std::cerr << "  gesture:" << ' ' << gcd.gesture << std::endl;
    std::cerr << "  fingers:" << ' ' << gcd.fingers << std::endl;
    std::cerr << "  zone:" << ' ' << g->zone.x1 << ' ' << g->zone.y1 << ' ' << g->zone.x2 << ' ' << g->zone.y2 << std::endl;
    std::cerr << "  duration:" << ' ' << g->duration << std::endl;
    return g; }

  void create_gesture(GestureConfigData gcd, vector<Gesture*> &gestures) {
    auto fb = framebuffer::get();
    auto structuredArgs_2 = fb->get_display_size();    auto fw = get<0>(structuredArgs_2);    auto fh = get<1>(structuredArgs_2);
    if (gcd.gesture != "") {
      if (gcd.gesture == "swipe") {
        gestures.push_back(build_swipe_gesture(gcd)); }
      else if (gcd.gesture == "tap") {
        gestures.push_back(build_tap_gesture(gcd)); }
      else {
        std::cerr << "Unknown gesture type:" << ' ' << gcd.gesture << std::endl; } } }

  vector<Gesture*> parse_config(vector<string> &lines) {
    GestureConfigData gcd;

    vector<Gesture*> gestures;


    for (auto line : lines) {
      str_utils::trim(line);
      if (line == "") {
        create_gesture(gcd, gestures);
        gcd = {}; }
      else if (line[0] == '#') {
        continue; }
      else {
        auto tokens = str_utils::split(line, '=');
        while (tokens.size() > 2) {
          tokens[tokens.size()-2] += "=" + tokens[tokens.size()-1];
          tokens.pop_back(); }

        if (tokens[0] == "gesture") {
          gcd.gesture = tokens[1]; }
        if (tokens[0] == "command") {
          gcd.command = tokens[1]; }
        if (tokens[0] == "count") {
          gcd.min_events = tokens[1]; }
        if (tokens[0] == "fingers") {
          gcd.fingers = tokens[1]; }
        if (tokens[0] == "zone") {
          gcd.zone = tokens[1]; }
        if (tokens[0] == "distance") {
          gcd.distance = tokens[1]; }
        if (tokens[0] == "duration") {
          gcd.duration = tokens[1]; }
        if (tokens[0] == "direction") {
          gcd.direction = tokens[1]; } } }

    create_gesture(gcd, gestures);
    return gestures; }; };


#endif