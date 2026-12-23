#pragma once
// Large, not time-critical objects go to PSRAM (internal RAM belongs to the engine, DMA and Wi-Fi; see CLAUDE.md, Memory rules).
// Without PSRAM (or if it is not initialised yet: on the P4 while global constructors run) it goes to the ordinary heap;
// on the host it is a plain new. The objects live until the end of the program, so there is no way to free them.
//   static Foo& foo = *psram_new<Foo>();
#include <new>
#include <utility>
#ifdef ARDUINO
#include <esp_heap_caps.h>
#endif
template <class T, class... A> T* psram_new(A&&... a) {
#ifdef ARDUINO
    void* p = heap_caps_malloc_prefer(sizeof(T), 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) abort();                                   // at start-up: without this there is nothing to run
    return new (p) T(std::forward<A>(a)...);
#else
    return new T(std::forward<A>(a)...);
#endif
}
