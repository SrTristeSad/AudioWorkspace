// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/tracktion_session.hpp"
#include <juce_events/juce_events.h>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cout << "Usage: aw_engine_probe input.wav output.tracktionedit\n";
        return 0;
    }
    try {
        juce::ScopedJuceInitialiser_GUI init;
        aw::TracktionSession session;
        aw::Project project;
        const auto duration = session.audioDuration(argv[1]);
        auto base = project.importBacking(argv[1], duration);
        project.setTrackGain(base, .85);
        session.loadProject(project, argv[2]);
        if (!session.save(argv[2])) throw std::runtime_error("failed to save edit");
        std::cout << "Tracktion edit saved\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
