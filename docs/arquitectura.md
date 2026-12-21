# Arquitectura

ModTaker-Launcher separa un núcleo independiente de la interfaz (`modtaker_core`, solo Qt Core/Network) de la capa de UI Qt Widgets (`src/ui/`).

## Layout de datos

La raíz de datos (`dataRoot`) contiene los datos compartidos entre instancias y el store de deduplicación:

```text
<dataRoot>/
  store/<aa>/<sha1>                  # objetos inmutables por SHA1 (descargas, nativas, futuros mods)
  versions/<id>/<id>.json            # symlink -> store (vanilla); JSON fusionado regular (loader)
  versions/<id>/<id>.jar             # symlink -> store
  libraries/...                      # symlinks -> store
  assets/indexes/<id>.json           # symlink -> store
  assets/objects/<aa>/<hash>         # symlink -> store
  instances/
    <id>/
      instance.json                  # { format, name, versionId }
      .minecraft/                    # --gameDir de la instancia (saves, configs, mods futuro)
      natives/                       # nativos extraídos symlinkeados al store + marcador
```

Las instancias no copian `versions`, `libraries` ni `assets`: el lanzamiento referencia directamente los compartidos de la raíz. Los archivos antiguos que ya estén en la raíz no se migran; si son válidos se siguen usando.

## Módulos del núcleo

- **`src/core/common/`**: `Result<T>` para propagar errores y utilidades de parseo JSON.
- **`src/core/meta/`**:
  - `VersionManifest` / `VersionInfo` / `AssetIndex`: parseo y validación de manifiesto, JSON de versión e índice de assets. `VersionInfo` acepta librerías con `downloads` clásicos y librerías Maven con `url`/`sha1` (y `size` opcional) en la raíz.
  - `RuleEvaluator` + `Environment`: reglas `allow`/`disallow` por SO, arquitectura y features.
  - `MavenCoordinate` / `LibraryResolver`: coordenadas Maven y separación entre librerías de classpath y `nativeJars`.
- **`src/core/store/content_store.{hpp,cpp}`**: store de contenido por SHA1. Valida el hash, escribe objetos de forma atómica, reutiliza o repara objetos existentes solo tras verificar su SHA1 y crea symlinks relativos (con fallback a copia en Windows) sin pisar archivos regulares salvo reemplazo explícito. `storeFile`/`storeBytes` y `linkObject` son la base para descargas, nativas y futuros mods.
- **`src/core/net/download_queue.{hpp,cpp}`**: cola asíncrona con `QNetworkAccessManager` (4 descargas concurrentes). Omite archivos ya válidos (tamaño + SHA1), escribe a `.part`, verifica y renombra; ante error aborta, limpia `.part` y emite `failed`. Con `setStoreRoot`, reutiliza objetos válidos del store para enlazar destinos sin descargar y, tras verificar una descarga, la mueve al store y crea el symlink en el destino.
- **`src/core/instances/instances.{hpp,cpp}`**: descubre `instances/*/instance.json`, crea instancias validando nombre seguro y versión instalada, actualiza solo `versionId` conservando el resto del JSON, elimina la carpeta de una instancia sin seguir symlinks ni tocar datos compartidos/store, y construye `LaunchPaths` con `.minecraft/` y `natives/` de la instancia y datos compartidos de la raíz.
- **`src/core/install/version_installer.{hpp,cpp}`**: orquesta la instalación (`fetchManifest`, `install` con `LoaderKind`). Activa el store en `<dataRoot>/store`, descarga el JSON de versión verificado contra el SHA1 del manifiesto, parsea `VersionInfo`, resuelve librerías con `Environment::current()` y encola cliente, librerías, índice de assets y objetos únicos de assets. Con Fabric/Quilt, tras instalar la base consulta la lista de loaders, descarga el perfil, obtiene los `.sha1` Maven que falten, fusiona argumentos y librerías (priorizando las del loader y deduplicando por `group:artifact`) en `versions/<loaderId>/<loaderId>.json` y descarga el jar del cliente y las librerías del loader. Emite `manifestReady`/`manifestFailed`, `progress`, `statusChanged`, `finished` y `failed`. `InstallOptions` permite cambiar las URLs base en tests.
- **`src/core/launch/`**:
  - `CommandBuilder`: función pura que construye los argumentos JVM y del juego, sustituyendo placeholders y validando features. En versiones antiguas sin `arguments.jvm` aplica los argumentos JVM base (`-Djava.library.path`, `-cp` y datos del launcher).
  - `installed_version`: escaneo de `versions/*/*.json` de la raíz compartida y preflight de archivos faltantes.
  - `native_extractor`: extrae los `nativeJars` legados al `natives/` de la instancia usando el store por SHA1 y symlinks relativos (zlib, sin `META-INF/`, con validación anti zip-slip); el marcador `.modtaker-natives` se invalida si falta un archivo o el symlink está roto.
  - `GameProcess`: ejecuta el comando con `QProcess` sin shell, combina canales y ofrece `stop()` (`terminate()` y `kill()` a los 2 s).
- **`src/core/java/java_locator.{hpp,cpp}`**: busca un Java compatible (`JAVA_HOME`, `PATH`, `/usr/lib/jvm`, `~/.jdks`, `~/.gradle/jdks`, `~/.sdkman`, `~/.local/share/PrismLauncher/java`).
- **`src/core/accounts/account.{hpp,cpp}`**: perfil offline.

## Flujos

### Instalación

1. La ventana pide el manifiesto al abrirse y rellena el combo con las releases compatibles (1.7.10+ y 26.x+). En 26.x se ignoran los argumentos `default-user-jvm` del manifiesto porque el Java lo elige el usuario.
2. Al pulsar **Instalar**, `VersionInstaller` descarga el JSON de la versión, el índice de assets y todos los archivos del juego en la raíz compartida, mostrando progreso en la barra. Los archivos quedan como symlinks al store y no se crean instancias automáticamente. Si se eligió Fabric o Quilt, a continuación descarga el perfil del loader, valida y completa los hashes de sus librerías Maven, genera el JSON fusionado y descarga el jar del cliente y las librerías que falten.
3. Al terminar, la UI refresca versiones e instancias instaladas y selecciona la versión instalada (la del loader si se eligió uno).

### Instancias

1. La UI lista las instancias de `<dataRoot>/instances` y selecciona la guardada en ajustes o la primera.
2. **Nueva...** pide nombre y versión instalada y crea `instances/<id>/.minecraft`, `instances/<id>/natives` e `instance.json`.
3. Cambiar el desplegable **Versión** actualiza el `versionId` de la instancia activa.
4. **Eliminar** confirma y borra solo la carpeta de esa instancia; nunca sigue symlinks ni toca `store/`, `versions/`, `libraries/` ni `assets/`.

### Lanzamiento

1. La UI exige una instancia activa, lee su JSON de versión y autocompleta Java según la versión de esa instancia.
2. Con el nick offline se crea la cuenta y se resuelven las librerías con `LibraryResolver`.
3. `missingLaunchFiles` comprueba el `.minecraft/` de la instancia, jar, librerías, índice de assets y Java en la raíz compartida antes de lanzar.
4. `extractNativeLibraries` extrae las nativas legadas al `natives/` de la instancia, enlazadas al store; dos instancias con la misma versión comparten los objetos nativos.
5. `CommandBuilder` genera el comando con `--gameDir` apuntando al `.minecraft/` de la instancia y `GameProcess` lo ejecuta; la salida se muestra en el log y **Detener** solicita la parada.

## Capa UI

`src/ui/main_window.{hpp,cpp}` contiene todo el formulario (carpeta de datos, instancias con Nueva/Eliminar, versión de la instancia, instalador con selector de loader y botón Cancelar, nick, Java, botones, estado, barra de progreso y log). Persiste `dataDirectory` (con `gameDirectory` como fallback antiguo), `selectedInstance`, nick, Java y versión a instalar con `QSettings`, y recibe `InstallOptions` y una ruta de ajustes opcional en el constructor para poder probarse contra el servidor HTTP local sin tocar la configuración real.
