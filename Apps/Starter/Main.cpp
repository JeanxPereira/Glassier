// The smallest program over Glassier: a view of its own in a window.
#include "StarterView.h"

#include <GlassierApp/ViewWindow.h>

int main(int argc, char** argv) { return Glassier::App::RunView(argc, argv, {.body = {360, 240}, .program = "Starter"}, StarterView{}); }
