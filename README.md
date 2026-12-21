# ModTaker-Launcher

Launcher de Minecraft para Linux escrito en C++20 y Qt 6 Widgets. Permite instalar versiones vanilla y loaders Fabric/Quilt desde sus metadatos oficiales, gestionar instancias con datos de juego separados y lanzarlas con un perfil offline y el Java del sistema.

## Estado y alcance

- **Plataforma:** Linux (prioridad). Windows tiene soporte básico en la búsqueda de Java; macOS no está contemplado.
- **Versiones:** vanilla 1.7.10–1.12.2 con `minecraftArguments` y 1.13+ / 26.x con `arguments` (probado con fixtures de 1.7.10, 1.12.2, 1.18.2, 1.20.1, 1.21.11 y 26.4.1; instalación y lanzamiento real verificados con 1.18.2 y Zulu 17, y con 1.20.1 y 26.4.1 en Linux y OpenJDK 25).
- **Loaders:** Fabric y Quilt sobre versiones modernas con `arguments` (1.13+). Al instalar se descarga el perfil del loader, se resuelven los hashes Maven que falten y se guarda un JSON fusionado en `versions/<loaderId>/`; el juego se lanza con el `mainClass` del loader.
- **Cuenta:** perfil offline (sin autenticación Microsoft).
- **Java:** se usa el Java instalado en el sistema; no se descarga ni se gestiona un runtime propio.
- **Instancias:** los datos compartidos (`versions/`, `libraries/`, `assets/`, `store/`) viven en la raíz de datos; cada instancia tiene `instances/<id>/instance.json`, su propio `.minecraft/` (`--gameDir`, saves, configs y futuros mods) y su carpeta `natives/`.
- **Deduplicación:** las descargas y las nativas extraídas se guardan una sola vez en `store/<aa>/<sha1>` y se enlazan con symlinks relativos en sus rutas correspondientes. Los mods futuros reutilizarán el mismo store.
- **Nativas legadas:** en versiones 1.7.10–1.18 los JAR de nativas se extraen al `natives/` de la instancia enlazados al store antes de lanzar.
- **Sin soporte todavía:** versiones anteriores a 1.7.10, Forge/NeoForge, mods (interfaz y gestión), assets legacy (`virtual`/`map_to_resources`), reanudación de descargas canceladas, configuración log4j (`logging.client`) que traen algunos JSON de versión, recolector de basura del store ni renombrar/duplicar/importar/exportar instancias. El juego arranca con la configuración log4j por defecto y los objetos del store huérfanos al borrar instancias no se eliminan todavía.

## Requisitos

- Compilador con C++20
- CMake 3.21+
- Qt 6.8+ con los módulos Core, Network, Widgets y Test
- Java del sistema instalado (Java 8 para 1.7.10–1.12.2, OpenJDK 17 o superior para las versiones modernas; las 26.x requieren Java 25)

## Compilar y probar

```bash
./build.sh
```

El script configura CMake en modo Debug en `./build`, compila con todos los núcleos disponibles y ejecuta `ctest`. La aplicación queda en `./build/bin/ModTakerLauncher`.

También se puede compilar y probar a mano:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

Los tests de UI usan `QT_QPA_PLATFORM=offscreen` (ya configurado en `CMakeLists.txt`).

## Uso

1. Indica la **carpeta de datos** (raíz compartida que contiene o contendrá `versions/`, `libraries/`, `assets/`, `store/` e `instances/`, por ejemplo `~/.minecraft`).
2. En **Instalar versión**, elige una release compatible (1.7.10+) del manifest de Mojang y, si quieres, un **Loader** (`Ninguno`, `Fabric` o `Quilt`). Pulsa **Instalar**: se instala primero la versión vanilla y después el loader (última estable de Fabric o primera disponible de Quilt). La barra de progreso muestra la descarga y, al terminar, la versión (o la versión con loader) aparece en el desplegable **Versión**. Durante la instalación aparece **Cancelar**, que detiene la descarga y borra los archivos parciales.
3. En **Instancia**, pulsa **Nueva...** y elige un nombre y una versión instalada (incluidas las versiones con loader). La instancia seleccionada usa su propio `.minecraft/` y su carpeta `natives/`; cambiar el desplegable **Versión** actualiza la versión de la instancia activa. **Eliminar** pide confirmación y solo borra la carpeta de esa instancia, sin tocar los datos compartidos ni el store.
4. Escribe el **nick offline** y revisa el campo **Java** (se autocompleta según la versión de la instancia activa; puedes cambiarlo).
5. Pulsa **Jugar** para lanzar el juego. El log de salida aparece en la parte inferior y **Detener** termina el proceso.

La carpeta de datos, la instancia seleccionada, el nick, la ruta de Java y la versión a instalar se guardan automáticamente con `QSettings` (ubicación nativa de Qt: `~/.config/ModTaker-Launcher/` en Linux). Se lee `gameDirectory` como compatibilidad si aún no existe `dataDirectory`. No hay migración automática de datos antiguos en la raíz: si ya tienes archivos válidos en `versions/`, `libraries/` o `assets/`, se siguen usando y las descargas nuevas pasan por el store.

Antes de lanzar se comprueba que exista la instancia, el JSON de versión, el jar cliente, las librerías, el índice de assets y un ejecutable de Java; si falta algo se muestra en el log sin iniciar el proceso. Después se extraen las nativas legadas (si las hay) al `natives/` de la instancia, enlazadas al store, y se lanza el juego con `--gameDir` apuntando al `.minecraft/` de la instancia.

## Estructura del proyecto

- `src/core/` — núcleo sin dependencias de Widgets (`modtaker_core`, enlaza Qt Core y Network):
  - `meta/`: manifiesto, versión, índice de assets, reglas y resolución de librerías.
  - `net/`: cola de descargas con verificación de tamaño y SHA1 y modo store con symlinks.
  - `store/`: store de contenido por SHA1 con enlaces simbólicos reutilizables por nativas y futuros mods.
  - `instances/`: creación, listado, cambio de versión, borrado seguro y rutas de lanzamiento de instancias.
  - `install/`: instalador de versiones vanilla y loaders Fabric/Quilt en la raíz compartida.
  - `launch/`: construcción del comando, detección de versiones instaladas y ejecución del proceso.
  - `java/`: localización del Java del sistema.
  - `accounts/`: perfil offline.
- `src/ui/` — ventana principal Qt Widgets (`MainWindow`).
- `tests/unit/` — tests de Qt Test; `tests/fixtures/` incluye manifiesto/versiones reales de Mojang y un `Probe.java` para pruebas de proceso.
- `docs/arquitectura.md` — descripción de módulos y flujos.
- `AGENTS.md` — guía de desarrollo para agentes.

## Licencia

Este proyecto se distribuye bajo los términos de la GNU General Public License v3.0 o posterior (`GPL-3.0-or-later`). Consulta el archivo [`LICENSE`](LICENSE).
