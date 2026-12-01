#pragma once

namespace studio::RussianTranslation {
// Install the bundled Qt translation with a small standard-dialog fallback.
// Call after creating QApplication and before constructing any UI.
void install();
}
