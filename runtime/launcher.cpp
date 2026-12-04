#include "ev3.h"
#include <exception>
int ev3_user_main();

#ifdef EV3STUDIO_BRICK
namespace ev3studio {
namespace detail {
void StartBrickRuntimeGuard();
void StopBrickRuntimeGuard() noexcept;
} // namespace detail
} // namespace ev3studio
#endif

int main() {
    int result = 0;
    try {
#ifdef EV3STUDIO_BRICK
        ev3studio::detail::StartBrickRuntimeGuard();
#endif
        result = ev3_user_main();
    } catch (const std::exception &error) {
        std::cerr << "EV3 Studio: " << error.what() << std::endl;
        result = 1;
    } catch (...) {
        std::cerr << "EV3 Studio: unknown C++ exception" << std::endl;
        result = 1;
    }
#ifdef EV3STUDIO_BRICK
    // A normal return owns shutdown. The watchdog must be joined before it starts.
    ev3studio::detail::StopBrickRuntimeGuard();
#endif
    ev3studio::detail::Shutdown();
    try {
        ev3studio::detail::RethrowTaskFailures();
    } catch (const std::exception &error) {
        std::cerr << "EV3 Studio: " << error.what() << std::endl;
        result = 1;
    } catch (...) {
        std::cerr << "EV3 Studio: unknown task exception" << std::endl;
        result = 1;
    }
    return result;
}
