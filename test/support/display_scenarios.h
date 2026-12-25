#pragma once

#include <stdio.h>
#include <string.h>
#include <initializer_list>
#include "display.h"

// Scripted screens for the display tests. The same scripts were run on the
// display code of v1.1 (frame counting, 10 frames a second) to make
// test/fixtures/display/v1_1_frames.txt; the tests run them on the current
// code, one update every 100 ms, and every frame must be the same.
//
// The recording can't be made again from this repo, so a script here is not
// edited. Where a screen was changed on purpose after v1.1, the comparison in
// display_unit_test.cpp leaves those frames out, and they have their own tests:
// - the direction change (v1.1: the arrow for 0.5 s; now a slide in and out).
// - Low brightness (v1.1: LED value 1, and the departure numbers in the High
//   colours; now LED value 2 for everything). Those frames are compared with
//   the change taken back, see sameAsV11() in the test.
struct ScenarioRunner {
    virtual ~ScenarioRunner() = default;
    // A new display, time starting at zero.
    virtual void begin(const char* name) = 0;
    virtual void setState(const DisplayState& state) = 0;
    virtual void play(DisplayAnimation animation) = 0;
    // Update and look at the frame, this many times, 100 ms apart.
    virtual void step(int frames) = 0;
};

inline DisplayState scenarioState(SystemState system_state) {
    DisplayState state {};
    state.system_state = system_state;
    return state;
}

inline DisplayState scenarioDeparture(const char* text, uint8_t walk_minutes, DisplayBrightness brightness) {
    DisplayState state = scenarioState(SystemState::DEPARTURES);
    strncpy(state.departure_text, text, sizeof(state.departure_text) - 1);
    state.walk_time_minutes = walk_minutes;
    state.brightness = brightness;
    return state;
}

inline DisplayState scenarioProblem(ProblemSymbol symbol, ProblemWord word, uint8_t code) {
    DisplayState state = scenarioState(SystemState::PROBLEM);
    state.problem_symbol = symbol;
    state.problem_word = word;
    state.problem_code = code;
    return state;
}

inline void runDisplayScenarios(ScenarioRunner& runner) {
    runner.begin("boot");
    runner.setState(scenarioState(SystemState::BOOT));
    runner.step(2);
    runner.play(DisplayAnimation::BOOT);
    runner.step(73);

    runner.begin("boot into connecting");
    runner.setState(scenarioState(SystemState::CONNECTING));
    runner.play(DisplayAnimation::BOOT);
    runner.step(75);

    for (DisplayBrightness brightness : { DisplayBrightness::HIGH, DisplayBrightness::LOW }) {
        runner.begin("plain screens");
        for (SystemState system_state : { SystemState::CONNECTING, SystemState::CONNECTED, SystemState::NO_DEPARTURES,
                                          SystemState::RECOVERED, SystemState::SETUP, SystemState::BOOT }) {
            DisplayState state = scenarioState(system_state);
            state.brightness = brightness;
            runner.setState(state);
            runner.step(45);
        }
    }

    runner.begin("connecting, a long time");
    runner.setState(scenarioState(SystemState::CONNECTING));
    runner.step(300);

    runner.begin("setup code");
    DisplayState setup = scenarioState(SystemState::SETUP);
    runner.setState(setup);
    runner.step(12);
    strcpy(setup.setup_code, "01234567");
    runner.setState(setup);
    runner.step(215);
    setup.brightness = DisplayBrightness::LOW;
    strcpy(setup.setup_code, "98765432");
    runner.setState(setup);
    runner.step(105);

    for (DisplayBrightness brightness : { DisplayBrightness::HIGH, DisplayBrightness::LOW }) {
        for (uint8_t walk : { uint8_t(0), uint8_t(4), uint8_t(40) }) {
            runner.begin("departure minutes");
            runner.setState(scenarioDeparture("Nu", walk, brightness));
            runner.step(2);
            runner.setState(scenarioDeparture("NU", walk, brightness));
            runner.step(1);
            for (int minutes = 0; minutes <= 33; minutes++) {
                char text[10];
                snprintf(text, sizeof(text), "%d min", minutes);
                runner.setState(scenarioDeparture(text, walk, brightness));
                runner.step(1);
            }
            for (const char* text : { "", "-", "abc", " 7 min", "300 min", "12", "1:23" }) {
                runner.setState(scenarioDeparture(text, walk, brightness));
                runner.step(1);
            }
        }

        runner.begin("departure clock");
        runner.setState(scenarioDeparture("00:12", 3, brightness));
        runner.step(150);
        runner.setState(scenarioDeparture("23:59", 3, brightness));
        runner.step(150);
    }

    struct { ProblemSymbol symbol; ProblemWord word; uint8_t code; } problems[] = {
        { ProblemSymbol::QUESTION, ProblemWord::WIFI, 12 },
        { ProblemSymbol::QUESTION, ProblemWord::SL, 32 },
        { ProblemSymbol::CROSS, ProblemWord::WIFI, 11 },
        { ProblemSymbol::CROSS, ProblemWord::SL, 23 },
        { ProblemSymbol::CROSS, ProblemWord::CODE, 52 },
        { ProblemSymbol::CROSS, ProblemWord::NONE, 0 },
        { ProblemSymbol::BANG, ProblemWord::NONE, 41 },
        { ProblemSymbol::NONE, ProblemWord::NONE, 0 },
    };
    for (DisplayBrightness brightness : { DisplayBrightness::HIGH, DisplayBrightness::LOW }) {
        runner.begin("problems");
        for (const auto& problem : problems) {
            DisplayState state = scenarioProblem(problem.symbol, problem.word, problem.code);
            state.brightness = brightness;
            runner.setState(state);
            runner.step(170);
        }
    }

    // A new message starts from its symbol; the same one goes on.
    runner.begin("problem changes");
    runner.setState(scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::SL, 32));
    runner.step(55);
    runner.setState(scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::SL, 32));
    runner.step(10);
    runner.setState(scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::SL, 31));
    runner.step(55);
    runner.setState(scenarioProblem(ProblemSymbol::CROSS, ProblemWord::SL, 31));
    runner.step(75);

    runner.begin("direction arrows");
    runner.setState(scenarioDeparture("5 min", 2, DisplayBrightness::HIGH));
    runner.step(3);
    runner.play(DisplayAnimation::DIRECTION_LEFT);
    runner.step(7);
    runner.play(DisplayAnimation::DIRECTION_RIGHT);
    runner.step(2);
    runner.setState(scenarioDeparture("12 min", 2, DisplayBrightness::LOW));
    runner.step(5);
    // Pressed again before the arrow is over: it starts again.
    runner.play(DisplayAnimation::DIRECTION_LEFT);
    runner.step(3);
    runner.play(DisplayAnimation::DIRECTION_RIGHT);
    runner.step(8);

    runner.begin("show code and lockout");
    runner.setState(scenarioProblem(ProblemSymbol::QUESTION, ProblemWord::SL, 32));
    runner.step(4);
    runner.play(DisplayAnimation::SHOW_CODE);
    runner.step(33);
    runner.setState(scenarioProblem(ProblemSymbol::BANG, ProblemWord::NONE, 41));
    runner.play(DisplayAnimation::SHOW_CODE);
    runner.step(33);
    runner.setState(scenarioState(SystemState::CONNECTING));
    runner.play(DisplayAnimation::LOCKOUT);
    runner.step(33);
    runner.play(DisplayAnimation::NONE);
    runner.step(2);

    runner.begin("hold fill");
    for (uint8_t rows = 0; rows <= 9; rows++) {
        DisplayState state = scenarioDeparture("3 min", 0, rows % 2 == 0 ? DisplayBrightness::HIGH : DisplayBrightness::LOW);
        state.hold_rows = rows;
        runner.setState(state);
        runner.step(1);
    }
    runner.setState(scenarioDeparture("3 min", 0, DisplayBrightness::HIGH));
    runner.step(2);

    runner.begin("rotated");
    for (SystemState system_state : { SystemState::CONNECTING, SystemState::NO_DEPARTURES, SystemState::SETUP }) {
        DisplayState state = scenarioState(system_state);
        state.rotate_display_180 = true;
        runner.setState(state);
        runner.step(12);
    }
    DisplayState rotated = scenarioDeparture("17 min", 5, DisplayBrightness::HIGH);
    rotated.rotate_display_180 = true;
    runner.setState(rotated);
    runner.step(2);
    runner.play(DisplayAnimation::DIRECTION_LEFT);
    runner.step(6);
    rotated.hold_rows = 3;
    runner.setState(rotated);
    runner.step(1);
    rotated = scenarioProblem(ProblemSymbol::CROSS, ProblemWord::WIFI, 11);
    rotated.rotate_display_180 = true;
    runner.setState(rotated);
    runner.step(85);
    rotated.rotate_display_180 = false;
    runner.setState(rotated);
    runner.step(3);
}
