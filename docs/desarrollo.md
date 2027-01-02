# Desarrollo de ZenithView

[Portada](../README.md) · [Guía de uso](guia.md) · [Licencia](../LICENSE) · [Avisos de terceros](../THIRD_PARTY_NOTICES.md)

Ejecuta los comandos de PowerShell desde la raíz del repositorio.

## Compilar en Windows

El proyecto usa C++20, Win32, Direct2D, DirectWrite, WIC y libmpv. En el primer arranque de la compilación,
`third_party/get_deps.ps1` descarga las dependencias de vídeo y comprueba sus huellas SHA-256.
Los iconos de Windows y Linux están incluidos. Para regenerarlos desde `res/zenith.svg` se usa Node.js con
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
.\tools\build-iphone-trial.ps1 -LlvmMingw $llvm -OutDirectory "$work\backup" -Evidence "$work\evidence"
.\build.ps1 -LlvmMingw $llvm -WorkDir $work -IPhoneDir "$work\backup"
.\tests\windows_smoke.ps1 -LlvmMingw $llvm -WorkDir $work
.\build.ps1 -LlvmMingw $llvm -WorkDir $work -Prueba
```

La compilación de Backup requiere PowerShell 7.4, el SDK de Windows con WinSQLite y .NET Framework 4.8.
Usa carpetas nuevas para los binarios y las capturas del simulador. El script compila y prueba primero
un teléfono simulado. El ejecutable de distribución integra su propio lector USB. La ventana comprueba
el lector antes de iniciarlo y mantiene un único proceso por sesión de lectura.

Pruebas adicionales sin teléfono físico

```powershell
.\tests\iphone_lab.ps1 -LlvmMingw $llvm
.\tests\iphone_probe.ps1 -LlvmMingw $llvm -Mode Simulate
node --no-addons tests/iphone_music.cjs
```

La distribución portátil contiene **ZenithView.exe** y **ZenithViewBackup.exe** en la misma carpeta.
El recurso 201 del visor contiene una copia idéntica de Backup. Así, los actualizadores anteriores
siguen recibiendo cuatro archivos de aplicación y tres de motor. Tras una actualización, el visor instalado
prepara Backup en el siguiente arranque. La copia portátil puede extraerlo al solicitarlo.
El acceso del menú Inicio se crea al instalar. El inicio automático se configura por separado en Backup.
La desinstalación conserva perfiles, historial y archivos copiados.

Sin `-IPhoneDir` solo se compila el visor. Usa una carpeta de trabajo separada para esa modalidad.
`-Prueba` separa los ajustes del visor. Si incluyes el ejecutable real de Backup, comparte los perfiles
de Backup de esa cuenta. Usa la compilación del simulador para pruebas aisladas.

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

La impresión de fotos usa el panel del visor. Las pruebas abren el menú y Ctrl+P,
comprueban los ocho valores EXIF, el cambio manual de orientación, los márgenes,
el tamaño de papel, las copias y la cancelación durante una lectura bloqueada.
En la compilación de pruebas, GDI dibuja en memoria y la cola se simula, sin llamar
a `StartDoc`. Para comprobar un controlador concreto hay que contrastar por separado
la vista previa con la salida de ese controlador.

Comprueba el orden de las ventanas de vídeo, miniatura y tiempo en Windows, la visibilidad
de los segundos durante la carga y el fundido, los cambios rápidos de dirección sobre la línea
y el aviso al abrir una copia truncada. Verifica las cuatro esquinas, el tamaño mínimo
y la opción de fijar y soltar una misma ventana desde foto y vídeo.
En audio se comprueban la flecha del vinilo, el arrastre de la lista, la rueda y el espacio
reservado para redimensionar. Las pruebas comparan también los píxeles del volumen
con la línea de reproducción.
Las pruebas de apertura lanzan un segundo proceso con archivos de ejemplo. Verifican
la sustitución en la misma ventana, la pausa, el modo compacto de audio, el cambio de carpeta,
la selección más reciente y la independencia entre fotos, vídeos y música. Con dos ventanas de
vídeo se comprueban la última activación y la protección de una exportación en curso.
`src/media_open.h` limita cada solicitud al mismo ejecutable y tipo de contenido.
El visor lee Mayús al arrancar. La prueba simula el estado de la tecla sin tocar el teclado.
Para comprobar el gesto en el explorador, abre un vídeo, abre otro con Mayús y activa la primera
ventana. Al abrir un tercer vídeo sin Mayús debe cambiar solo la primera.
Las confirmaciones y avisos propios usan `Dialogs::Show` y el panel de Direct2D.
Se comprueban la cancelación segura, la navegación pendiente al terminar una canción,
el cambio de pista durante una confirmación, las opciones de sobrescritura, el progreso
y el color personalizado. Los selectores de archivo, carpeta y paleta son de Windows.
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
propia como `zenith-v1.1.0`. Usa un número de versión nuevo en cada entrega.

Prepara un único commit en windows-updates con stable.txt, app.zip, runtime.zip
y .gitattributes. Publica primero la etiqueta de ese commit con el nombre
`windows-x64-1.1.0` para la versión 1.1.0, sustituyendo el número en cada entrega.
Comprueba que ambos ZIP de esa etiqueta se pueden descargar y coinciden con las huellas
firmadas. Después avanza la rama windows-updates hasta el mismo commit. Conserva las etiquetas
anteriores para las descargas pendientes. Nunca reutilices un número de versión.

El manifiesto y los paquetes son los únicos archivos de actualización. Las claves privadas
y los ajustes locales quedan fuera del repositorio.

## Identidad y compatibilidad en Windows

`src/app_id.h` define los nombres de cada edición. El visor usa **ZenithView** para el ejecutable,
la ventana, las asociaciones y la carpeta de ajustes. La compilación con `-Prueba` define
`ZENITH_TEST_BUILD` y utiliza **ZenithViewPrueba** para mantener ambos perfiles separados.

`src/version.h` fija la versión de Windows. `res/zenith.rc` incorpora el icono, el asistente de
actualización y `res/zenith.manifest` en el ejecutable. Al cambiar de versión, revisa también
la versión del manifiesto y la de `res/LEEME.txt`.

El campo `ProductName` conserva la cadena `Zenith View` que verifican los actualizadores.
Al cambiar una etiqueta visible, comprueba los identificadores del registro, las asociaciones
y la actualización desde una copia anterior.

### Código experimental para Linux

`linux/` contiene el visor de fotos y vídeos para Linux. Tiene su propia versión y se compila
por separado con CMake. El ejecutable `zenithview`, el lanzador `zenithview.desktop` y los iconos
de `res/icons/hicolor/` deben coincidir. Esta edición queda fuera del canal de actualizaciones de Windows.

### Revisión de cambios externos

Consulta los [créditos del proyecto](../THIRD_PARTY_NOTICES.md) para comparar el código con
la revisión inicial `5671bf1`. Si ya tienes configurado el remoto de lectura `upstream`,
`git fetch upstream --tags` permite revisar otras versiones. Evalúa cada cambio en una rama de
prueba y comprueba el instalador, las dependencias, la navegación y las actualizaciones antes
de integrarlo.

### Mantener la portada

Al preparar una entrega, actualiza el enlace de descarga del [README](../README.md) con
la etiqueta y el nombre del ZIP que se va a publicar. Conserva los enlaces a la guía y a la licencia.
Si cambia la interfaz, vuelve a capturar las vistas afectadas con archivos de ejemplo y revisa
los [créditos de las capturas](guia.md#créditos-de-las-capturas).
