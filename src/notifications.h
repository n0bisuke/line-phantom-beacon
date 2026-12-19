#pragma once

#include "phantom_events.h"

namespace notifications {

void begin();
void update(phantom::Event event, unsigned long now, bool wifi, bool ready);

}  // namespace notifications
