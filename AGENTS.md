# AGENTS.md

Guía para agentes que trabajen en ModTaker-Launcher.

## Stack y targets

- C++20, Qt 6.8+ Widgets (sin QML), CMake 3.21+.
- `modtaker_core` (librería estática en `src/core/`): solo Qt Core y Network. No debe incluir cabeceras de Widgets.
- `ModTakerLauncher` (`src/main.cpp` + `src/ui/`): ejecutable Qt Widgets.
- Tests de Qt Test en `tests/unit/`, registrados con `add_modtaker_test` en `CMakeLists.txt`; `tst_main_window` se registra aparte con `QT_QPA_PLATFORM=offscreen`.

## Comandos

```bash
./build.sh                                   # CMake Debug en ./build + build + ctest
cmake --build build -j"$(nproc)"             # reconstruir
ctest --test-dir build --output-on-failure   # ejecutar tests
./build/bin/tst_version_installer            # ejecutar un test concreto
QT_QPA_PLATFORM=offscreen timeout 2s ./build/bin/ModTakerLauncher   # smoke test de la app
```

## Convenciones

- Errores esperables mediante `Result<T>` (`src/core/common/result.hpp`), sin excepciones.
- `Environment` es inyectable en las reglas; en producción se usa `Environment::current()`.
- `LibraryResolver` separa classpath y `nativeJars` (las nativas modernas van al classpath).
- `ContentStore` guarda objetos por SHA1 en `store/<aa>/<sha1>`, valida el hash, escribe de forma atómica y enlaza con symlinks relativos (fallback a copia en Windows); no pisa archivos regulares sin reemplazo explícito.
- Instancias: datos compartidos en la raíz (`versions/`, `libraries/`, `assets/`, `store/`); cada instancia en `instances/<id>/` con `instance.json`, `.minecraft/` y `natives/`. Borrar una instancia nunca sigue symlinks ni toca datos compartidos.
- `extractNativeLibraries` extrae `nativeJars` al `natives/` de la instancia usando el store y symlinks con zlib, ignora `META-INF/` y rechaza rutas inseguras (zip-slip).
- `CommandBuilder` es una función pura: los placeholders desconocidos y features no implementadas son error.
- `GameProcess` usa `QProcess` sin shell y emite `started`, `outputReceived`, `finished` y `failed`.
- Descargas: comprobar tamaño + SHA1, escribir a `.part`, verificar y renombrar; con store activo mover al store y crear symlink en el destino; borrar `.part` al fallar o cancelar. URLs base configurables vía `InstallOptions` para tests.
- Cancelación: `DownloadQueue::cancel()` y `VersionInstaller::cancel()` limpian `.part` y estado sin emitir `failed`/`finished`; el instalador emite `cancelled()`.
- Ajustes de UI con `QSettings` nativo (organización `ModTaker-Launcher`, app `ModTakerLauncher`); el constructor de `MainWindow` acepta una ruta INI para aislar tests. Claves: `dataDirectory` (fallback `gameDirectory`), `selectedInstance`, nick, Java e `installVersion`; la versión vive en `instance.json`.
- Comentarios solo para el “por qué” no evidente, en una línea.
- Lógica no trivial (ramas, bucles, parsers, red, seguridad) lleva test. Los tests de red usan el servidor HTTP local de `tests/unit/http_test_server.hpp`; los de UI, Java falso y `QT_QPA_PLATFORM=offscreen`.
- Cada archivo `.cpp`/`.hpp` de `src/` y `tests/` empieza con las dos líneas SPDX (`GPL-3.0-or-later`).

## Alcance y prioridades

- Prioridad Linux; Windows solo básico y macOS ignorado.
- Vanilla 1.7.10+ (1.7.10–1.12.2 con `minecraftArguments` y 1.13+/26.x con `arguments`; fixtures 1.7.10, 1.12.2, 1.18.2, 1.20.1, 1.21.11 y 26.4.1), instancias con datos compartidos y dedup por symlinks, perfil offline, Java del sistema.
- No añadir sin que se pida: auth Microsoft, loaders/mods, auto-descarga de Java, assets legacy ni reanudación de descargas canceladas.

## Directorios que no se tocan

- `build/`, `cmake-build-debug/`, `.idea/` — artefactos locales; no editar ni borrar salvo petición expresa.
- No hacer commits ni push por iniciativa propia.
