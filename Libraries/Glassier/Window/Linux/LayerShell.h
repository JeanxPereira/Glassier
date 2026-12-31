#pragma once

#include <wayland-client.h>

// The layer shell's protocol names an argument `namespace`. What its header includes in turn is already in.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wkeyword-macro"
#define namespace name_space
#include <wlr-layer-shell-unstable-v1-client-protocol.h>
#undef namespace
#pragma clang diagnostic pop
