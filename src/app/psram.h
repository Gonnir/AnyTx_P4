#pragma once
// Nagy, nem időkritikus objektumok a PSRAM-ba (a belső RAM a motoré, a DMA-é és a Wi-Fi-é; lásd CLAUDE.md, Memória-szabályok).
// PSRAM nélkül (vagy ha még nincs inicializálva: a P4-en a globális konstruktorok idején) a szokásos kupacra kerül;
// hoston sima new. Az objektumok a program végéig élnek, ezért nincs hozzá felszabadítás.
//   static Foo& foo = *psram_new<Foo>();
#include <new>
#include <utility>
#ifdef ARDUINO
#include <esp_heap_caps.h>
#endif
template <class T, class... A> T* psram_new(A&&... a) {
#ifdef ARDUINO
    void* p = heap_caps_malloc_prefer(sizeof(T), 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) abort();                                   // induláskor: enélkül nincs mit futtatni
    return new (p) T(std::forward<A>(a)...);
#else
    return new T(std::forward<A>(a)...);
#endif
}
