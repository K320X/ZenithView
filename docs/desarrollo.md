# Desarrollo de ZenithView

[Portada](../README.md) · [Guía de uso](guia.md) · [Licencia](../LICENSE) · [Avisos de terceros](../THIRD_PARTY_NOTICES.md)

Ejecuta los comandos de PowerShell desde la raíz del repositorio.

## Compilar en Windows

El proyecto usa C++20, Win32, Direct2D, DirectWrite, WIC y libmpv. En el primer arranque de la compilación,
`third_party/get_deps.ps1` descarga las dependencias de vídeo y comprueba sus huellas SHA-256.
El icono está incluido en el repositorio. Para regenerarlo desde el SVG se usa Node.js con
`sharp` y `node res/make_zenith_icon.cjs`.

### LLVM-MinGW y SDK de Windows

Usa el paquete UCRT x86_64 de [LLVM-MinGW 20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215).
La huella SHA-256 del ZIP utilizado es `3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797`.
Descomprime el paquete en la carpeta de trabajo o ajusta la ruta de `$llvm`.
El SDK de Windows aporta el compilador de recursos `rc.exe`. Para el asistente de actualizaciones
se usa el compilador de .NET Framework 4.8 de Windows. Se incorpora al ejecutable como recurso.

```powershell
$work = Join-Path $env:LOCALAPPDATA 'ZenithView-Dev'
$llvm = Join-Path $work 'llvm-mingw-20261215-ucrt-x86_64'
.\build.ps1 -LlvmMingw $llvm -WorkDir $work
.\tests\windows_smoke.ps1 -LlvmMingw $llvm -WorkDir $work
.\build.ps1 -LlvmMingw $llvm -WorkDir $work -Prueba
```

La prueba requiere FFmpeg con libx264 y libx265 en una de las rutas anteriores, también
en PATH. Genera fotos JPEG, PNG, BMP y TIFF y dos MP4, uno con orientación de móvil.
También genera audios silenciosos MP3, WAV, AIFF y FLAC para comprobar la reproducción,
el salto al pulsar, el arrastre del vinilo y del minirreproductor, el orden de la lista,
la transición reversible de 400 ms, el modo aleatorio, la repetición y el avance automático
al finalizar una pista. Se comprueba el cierre completo de la lista sobre los controles,
el recorte de la ventana compacta y la recuperación del marco normal al salir.
En la misma carpeta se comprueba la navegación separada de la galería.
Verifica el zoom por porcentaje, quitar el espejo tras reabrir, ambas exportaciones,
la cancelación, la protección de archivos existentes y el intervalo de actualización.
Verifica la identidad del ejecutable,
el guardado de preferencias, la decodificación WIC y la reproducción hasta el final en mpv.
En ventanas ocultas comprueba los botones de ventana, bienvenida, foto, vídeo, recorte, información
y miniaturas al 100, 125, 150 y 200 % de escala. Verifica qué orden se enviaría al soltar, sin abrir
diálogos visibles ni modificar las fotos o vídeos. Prueba la cancelación al soltar fuera, cambiar de botón, perder la
captura, pulsar Esc o desactivar la ventana. Con el MP4 comprueba también reproducción, silencio,
volumen, las cinco velocidades y desplazamiento por la línea de tiempo. Verifica la pausa al pulsar,
la vista previa, la posición al soltar y la cancelación con Esc o al perder la captura del ratón.
Comprueba el orden de las ventanas de vídeo, miniatura y tiempo en Windows, la visibilidad
de los segundos durante la carga y el fundido, los cambios rápidos de dirección sobre la línea
y el aviso al abrir una copia truncada. Verifica las cuatro esquinas, el tamaño mínimo
y la opción de fijar y soltar una misma ventana desde foto y vídeo.
En audio se comprueban la flecha del vinilo, el arrastre de la lista, la rueda y el espacio
reservado para redimensionar. Las pruebas comparan también los píxeles del volumen
con la línea de reproducción.
También se comprueban
el centrado común de la barra, la desaceleración de las miniaturas, la inversión de la animación,
la ocultación con el puntero quieto y la posición de la línea en las capas de Direct2D.
Se comprueba que la línea y la barra recuperen la misma opacidad en cada fotograma de prueba
con y sin miniaturas, incluso al interrumpir la bajada.
La prueba del selector comprueba la ubicación inicial en la bienvenida, fotos, vídeos y
una carpeta de dispositivo simulada. También verifica que la opción se omite en ambos
modos de audio. La prueba de subcarpetas usa 100 carpetas con diez fotos cada una. Comprueba el orden,
los nombres repetidos, el cruce entre carpetas y la cancelación. Para el acceso sin letra de unidad
usa un objeto local de Windows como ejemplo. El acceso USB requiere una prueba con el teléfono real.
Se compara el menú de **Más** con el del clic derecho y se comprueba que al pasar el ratón solo
aparezca la etiqueta. También se prueban el selector hexadecimal, el contraste de 4096 colores,
el cambio de acento con el vídeo pausado y la transparencia entre los botones de ventana.
Las pruebas del panel comprueban que se mantiene dentro del visor a distintas escalas,
que el ratón solo confirma al soltar dentro del botón y que la descarga necesita
una aceptación explícita en modo manual. Simulan la comunicación local de progreso
y verifican el dibujo de los símbolos y el brillo de las estrellas en todos los estados.
En foto y vídeo simulan también una comprobación sin novedades y otra con una descarga
verificada. Comprueban que las descargas automáticas permanecen en silencio y que puedes
reiniciar desde el menú. Una descarga manual que hayas ocultado espera a que acabes de
editar antes de mostrar las opciones de instalación.
Se prueban los laterales sin botones, la información de cámara, los giros,
el espejo y el reinicio de la orientación al navegar. La prueba inspecciona el mapa de bits,
el texto y la lista de archivos en memoria sin escribir en el portapapeles de Windows.
Las pruebas de escritura usan copias desechables. Comparan la foto y la miniatura en las ocho
orientaciones EXIF, el guardado de la tira entre ventanas y la reapertura del archivo.
Se comprueba que el editor de orientación se limita a la matriz, que un bloqueo de escritura
conserva el archivo, que Ctrl+Z vuelve a invertir la imagen y que el espejo queda grabado
sin duplicados. Se verifica la igualdad del audio y de todos los fotogramas esperados
incluso al ignorar los metadatos y al fijar un espejo de una versión anterior.
Se comprueba que la tira de vídeo permanece opaca y conserva el mismo contenido al desplazarse.
También se comprueba el color del fondo antes del primer dibujado y que la capa de carga
se retira al empezar a reproducir o al abrir un vídeo en pausa.
Al terminar compara las huellas de los archivos de referencia con las originales.
Usa un registro privado para probar el alta, la actualización y la baja de las 35 asociaciones.
La prueba de registro deja fuera los accesos del menú Inicio y la elección del visor predeterminado.

### Medir el tiempo de apertura

Al abrir una foto, Windows prepara el lienzo de Direct2D mientras otro hilo decodifica la
imagen. La primera subida a la gráfica se hace con ambos listos. Al abrir directamente un
vídeo, el reproductor usa sus propias capas y el lienzo de fotos se crea al cambiar a una foto.

Para comparar cambios de arranque, compila las revisiones con el mismo compilador en modo
optimizado y usa el mismo motor de vídeo. Abre un proceso nuevo por muestra con archivos de
prueba locales, el mismo tamaño de ventana y perfiles aislados. Alterna el orden de las
versiones y separa una ronda de calentamiento. Mide con `QueryPerformanceCounter` desde
antes de `CreateProcessW` hasta el primer `EndDraw` correcto con la imagen o hasta
`MPV_EVENT_PLAYBACK_RESTART` en vídeo. La mera creación de la ventana puede preceder a la
imagen. Informa de la mediana y del percentil 90 por formato. Mide por separado el caso
de una consulta automática y comprueba que al cerrar antes de 5 segundos no arranca el
asistente. Usa copias desechables para las pruebas de actualización. Con una versión anterior
y un perfil aislado, comprueba también el cierre durante la descarga. Espera a que termine
el asistente y compara los siete archivos instalados con el manifiesto firmado.

### Visual C++ de Microsoft

Con las Build Tools de Visual Studio 2022 y el componente de desarrollo para escritorio en C++,
ejecuta `.\build.ps1`. El parámetro opcional `-Prueba` genera una edición con identidad independiente.
Sin `-WorkDir` los resultados se escriben en `build/` y las bibliotecas se guardan bajo `third_party/`.

## Preparar una actualización

Después de compilar y validar, usa tools/package-update.ps1 con -Build apuntando a la
carpeta de la edición normal y -Output a una carpeta nueva. El script usa la clave de firma
local de Windows CNG y comprueba su correspondencia con la clave pública de ZenithUpdate.cs.
Los equipos sin esa clave pueden compilar y verificar las actualizaciones. Para cambiar de
equipo de firma se necesita una transición de la clave pública antes de retirar la anterior.

Para validar el paquete compila tests/windows_update.cs junto con src/ZenithUpdate.cs,
con UpdateChecks como clase de entrada y las mismas referencias .NET de build.ps1.
Pasa al verificador la carpeta de paquetes y un ZenithView.exe anterior. Verifica
la firma, el rechazo de cambios y de versiones repetidas, y la recuperación ante un archivo
bloqueado en una carpeta temporal. Publica el código correspondiente en main con una etiqueta
propia como `zenith-v1.0.7`. Usa un número de versión nuevo en cada entrega.

Prepara un único commit en windows-updates con stable.txt, app.zip, runtime.zip
y .gitattributes. Publica primero la etiqueta de ese commit con el nombre
`windows-x64-1.0.7` para la versión 1.0.7, sustituyendo el número en cada entrega.
Comprueba que ambos ZIP de esa etiqueta se pueden descargar y coinciden con las huellas
firmadas. Después avanza la rama windows-updates hasta el mismo commit. Conserva las etiquetas
anteriores para las descargas pendientes. Nunca reutilices un número de versión.

El manifiesto y los paquetes son los únicos archivos de actualización. Las claves privadas
y los ajustes locales quedan fuera del repositorio.

## Mantenimiento del código de origen

La base de la edición de Windows es [Pachiri 1.0.1 de DustHandler](https://github.com/dusthandler/Pachiri/tree/v1.0.1)
(`5671bf1`). La carpeta `linux/` y sus recursos corresponden al proyecto original.
Las versiones de ZenithView siguen su propio ciclo de publicación.

Para revisar una versión del proyecto original, consulta primero `git remote -v`.
En un clon nuevo, añade el remoto de lectura si todavía no existe.

```powershell
git remote add upstream https://github.com/dusthandler/Pachiri.git
git remote set-url --push upstream disabled://upstream
git fetch upstream --tags
```

Si `upstream` ya apunta al proyecto original, basta con `git fetch upstream --tags`.
Compara la versión que quieras evaluar con `v1.0.1` e integra los cambios que procedan en una rama de prueba.
Revisa en especial `src/app_id.h`, `src/version.h`, los recursos de Windows, el instalador y las dependencias.
Compila ambas ediciones y repite las pruebas de navegación multimedia y actualización.

### Identidad y compatibilidad en Windows

El ejecutable público, el nombre de la ventana y la carpeta de ajustes utilizan **ZenithView**.
La edición de prueba usa **ZenithViewPrueba**. Los identificadores internos `PACHIRI_*`
se resuelven a los valores de la edición correspondiente. Los nombres de los ficheros
`res/pachiri.rc` y `res/pachiri.manifest` forman parte de la compilación.

El campo de versión `ProductName` conserva la cadena `Zenith View` que verifican los
actualizadores antiguos. Al cambiar una etiqueta visible, comprueba los identificadores
de registro, las asociaciones y la actualización desde una copia anterior.

### Mantener la portada

Al preparar una entrega, actualiza el enlace de descarga del [README](../README.md) con
la etiqueta y el nombre del ZIP que se va a publicar. Conserva los enlaces a la guía y a la licencia.
Si cambia la interfaz, vuelve a capturar las vistas afectadas con archivos de ejemplo y revisa
los [créditos de las capturas](guia.md#créditos-de-las-capturas).
