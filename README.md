# ModTaker-Launcher

Launcher de Minecraft vanilla para Linux escrito en C++20 y Qt 6 Widgets. Permite instalar versiones vanilla desde los servidores de Mojang, detectar las versiones presentes en una carpeta `.minecraft` y lanzarlas con un perfil offline y el Java del sistema.

## Estado y alcance

- **Plataforma:** Linux (prioridad). Windows tiene soporte básico en la búsqueda de Java; macOS no está contemplado.
- **Versiones:** vanilla 1.7.10–1.12.2 con `minecraftArguments` y 1.13+ / 26.x con `arguments` (probado con fixtures de 1.7.10, 1.12.2, 1.18.2, 1.20.1, 1.21.11 y 26.4.1; instalación y lanzamiento real verificados con 1.18.2 y Zulu 17, y con 1.20.1 y 26.4.1 en Linux y OpenJDK 25).
- **Cuenta:** perfil offline (sin autenticación Microsoft).
- **Java:** se usa el Java instalado en el sistema; no se descarga ni se gestiona un runtime propio.
- **Nativas legadas:** en versiones 1.7.10–1.18 los JAR de nativas se extraen a `natives/<versión>` antes de lanzar.
- **Sin soporte todavía:** versiones anteriores a 1.7.10, loaders/mods, assets legacy (`virtual`/`map_to_resources`), reanudación de descargas canceladas ni la configuración log4j (`logging.client`) que traen algunos JSON de versión; el juego arranca con la configuración por defecto.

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

1. Indica la **carpeta de juego** (la que contiene o contendrá `versions/`, `libraries/` y `assets/`, normalmente `~/.minecraft`).
2. En **Instalar versión**, elige una release compatible (1.7.10+) del manifest de Mojang y pulsa **Instalar**. La barra de progreso muestra la descarga y, al terminar, la versión aparece en el desplegable **Versión**. Durante la instalación aparece **Cancelar**, que detiene la descarga y borra los archivos parciales.
3. Elige la **versión**, escribe el **nick offline** y revisa el campo **Java** (se autocompleta buscando un JDK compatible; puedes cambiarlo).
4. Pulsa **Jugar** para lanzar el juego. El log de salida aparece en la parte inferior y **Detener** termina el proceso.

La carpeta de juego, el nick, la ruta de Java y las versiones seleccionadas se guardan automáticamente con `QSettings` (ubicación nativa de Qt: `~/.config/ModTaker-Launcher/` en Linux).

Antes de lanzar se comprueba que existan el JSON de versión, el jar cliente, las librerías, el índice de assets y un ejecutable de Java; si falta algo se muestra en el log sin iniciar el proceso. Después se extraen las nativas legadas (si las hay) y se lanza el juego.

## Estructura del proyecto

- `src/core/` — núcleo sin dependencias de Widgets (`modtaker_core`, enlaza Qt Core y Network):
  - `meta/`: manifiesto, versión, índice de assets, reglas y resolución de librerías.
  - `net/`: cola de descargas con verificación de tamaño y SHA1.
  - `install/`: instalador de versiones vanilla.
  - `launch/`: construcción del comando, detección de versiones instaladas y ejecución del proceso.
  - `java/`: localización del Java del sistema.
  - `accounts/`: perfil offline.
- `src/ui/` — ventana principal Qt Widgets (`MainWindow`).
- `tests/unit/` — tests de Qt Test; `tests/fixtures/` incluye manifiesto/versiones reales de Mojang y un `Probe.java` para pruebas de proceso.
- `docs/arquitectura.md` — descripción de módulos y flujos.
- `AGENTS.md` — guía de desarrollo para agentes.

## Licencia

Este proyecto se distribuye bajo los términos de la GNU General Public License v3.0 o posterior (`GPL-3.0-or-later`). Consulta el archivo [`LICENSE`](LICENSE).
