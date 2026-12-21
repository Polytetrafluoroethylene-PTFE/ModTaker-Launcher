# TODO

## Loaders

- [ ] Selector de versión de loader (ahora Fabric usa la última estable y Quilt la primera disponible).
- [ ] Forge y NeoForge (instalador con procesadores y librerías generadas).
- [ ] Repositorios Maven sin sidecar `.sha1` (hoy se reporta error claro al instalar).

## Soporte de mods

- [ ] Gestión de mods por instancia en `instances/<id>/.minecraft/mods/`.
- [ ] Instalar/eliminar/añadir mods desde la UI usando el `ContentStore` existente (`store/<aa>/<sha1>` + symlink relativo).
- [ ] Evitar duplicados por SHA1 entre instancias y detectar mods con el mismo hash.
- [ ] Validar que borrar un mod desde una instancia no borre el objeto compartido del store si otra instancia lo usa.

## Analizador de espacio salvado con symlinks

- [ ] Calcular espacio real ocupado por la raíz de datos separando bytes del store y bytes de symlinks.
- [ ] Estimar espacio ahorrado por deduplicación (tamaño lógico de enlaces frente a objetos únicos).
- [ ] Mostrar el resumen en la UI o en un diálogo de diagnóstico.
- [ ] Gestionar symlinks rotos y archivos regulares antiguos sin contarlos dos veces.
