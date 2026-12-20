# Arquitectura

ModTaker-Launcher separa un núcleo independiente de la interfaz (`modtaker_core`, solo Qt Core/Network) de la capa de UI Qt Widgets (`src/ui/`).

## Módulos del núcleo

- **`src/core/common/`**: `Result<T>` para propagar errores y utilidades de parseo JSON.
- **`src/core/meta/`**:
  - `VersionManifest` / `VersionInfo` / `AssetIndex`: parseo y validación de manifiesto, JSON de versión e índice de assets.
  - `RuleEvaluator` + `Environment`: reglas `allow`/`disallow` por SO, arquitectura y features.
  - `MavenCoordinate` / `LibraryResolver`: coordenadas Maven y separación entre librerías de classpath y `nativeJars`.
- **`src/core/net/download_queue.{hpp,cpp}`**: cola asíncrona con `QNetworkAccessManager` (4 descargas concurrentes). Omite archivos ya válidos (tamaño + SHA1), escribe a `.part`, verifica y renombra; ante error aborta, limpia `.part` y emite `failed`.
- **`src/core/install/version_installer.{hpp,cpp}`**: orquesta la instalación (`fetchManifest`, `install`). Descarga el JSON de versión verificado contra el SHA1 del manifiesto, parsea `VersionInfo`, resuelve librerías con `Environment::current()` y encola cliente, librerías, índice de assets y objetos únicos de assets. Emite `manifestReady`/`manifestFailed`, `progress`, `statusChanged`, `finished` y `failed`. `InstallOptions` permite cambiar las URLs base en tests.
- **`src/core/launch/`**:
  - `CommandBuilder`: función pura que construye los argumentos JVM y del juego, sustituyendo placeholders y validando features. En versiones antiguas sin `arguments.jvm` aplica los argumentos JVM base (`-Djava.library.path`, `-cp` y datos del launcher).
  - `installed_version`: escaneo de `versions/*/*.json`, rutas locales (`natives/<id>`) y preflight de archivos faltantes.
  - `native_extractor`: extrae los `nativeJars` legados a `natives/<id>` (zlib, sin `META-INF/`, con validación anti zip-slip).
  - `GameProcess`: ejecuta el comando con `QProcess` sin shell, combina canales y ofrece `stop()` (`terminate()` y `kill()` a los 2 s).
- **`src/core/java/java_locator.{hpp,cpp}`**: busca un Java compatible (`JAVA_HOME`, `PATH`, `/usr/lib/jvm`, `~/.jdks`, `~/.gradle/jdks`, `~/.sdkman`, `~/.local/share/PrismLauncher/java`).
- **`src/core/accounts/account.{hpp,cpp}`**: perfil offline.

## Flujos

### Instalación

1. La ventana pide el manifiesto al abrirse y rellena el combo con las releases compatibles (1.7.10+ y 26.x+). En 26.x se ignoran los argumentos `default-user-jvm` del manifiesto porque el Java lo elige el usuario.
2. Al pulsar **Instalar**, `VersionInstaller` descarga el JSON de la versión, el índice de assets y todos los archivos del juego, mostrando progreso en la barra.
3. Al terminar, la UI refresca las versiones instaladas y selecciona la recién instalada.

### Lanzamiento

1. La UI escanea `versions/*/*.json` de la carpeta de juego y autocompleta Java según la versión elegida.
2. Con el nick offline se crea la cuenta y se resuelven las librerías con `LibraryResolver`.
3. `missingLaunchFiles` comprueba jar, librerías, índice de assets y Java antes de lanzar.
4. `extractNativeLibraries` extrae las nativas legadas a `natives/<id>`; en versiones sin `nativeJars` no hay nada que extraer.
5. `CommandBuilder` genera el comando y `GameProcess` lo ejecuta; la salida se muestra en el log y **Detener** solicita la parada.

## Capa UI

`src/ui/main_window.{hpp,cpp}` contiene todo el formulario (carpeta de juego, versión instalada, instalador con botón Cancelar, nick, Java, botones, estado, barra de progreso y log). Persiste carpeta, nick, Java y selecciones con `QSettings`, y recibe `InstallOptions` y una ruta de ajustes opcional en el constructor para poder probarse contra el servidor HTTP local sin tocar la configuración real.
