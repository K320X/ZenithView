<p align="center"><img src="res/zenith.svg" width="104" alt="Cumbre y sol naranja"></p>

# ZenithView

Visor de fotos y reproductor de vídeo y audio para Windows 10 y 11 de 64 bits. Con **Re Pág** y **Av Pág** puedes
recorrer una carpeta con imágenes y vídeos mezclados sin salir de la ventana.

Esta edición independiente parte de [Pachiri 1.0.1 de DustHandler](https://github.com/dusthandler/Pachiri/releases/tag/v1.0.1)
(`5671bf1`). La primera versión de ZenithView fue la **0.1.0**, modificada el 29 de diciembre de 2026.
Conserva el código de reproducción y decodificación de Pachiri. Cambian la identidad de Windows, la
pantalla de bienvenida y la preparación de la compilación. La carpeta `linux/` corresponde a Pachiri.

## Descargar para Windows

**[Descargar ZenithView 1.0.7 para Windows x64](https://github.com/K320X/ZenithView/releases/download/zenith-v1.0.7/ZenithView-1.0.7-Windows-x64.zip)** · [Todas las versiones](https://github.com/K320X/ZenithView/releases)

1. Extrae el ZIP completo en una carpeta donde puedas escribir.
2. Abre **ZenithView.exe**. El visor funciona con todas sus herramientas desde esa carpeta.
3. Si quieres tenerlo en Inicio y en «Abrir con», pulsa **Instalar ZenithView**. Verás
   la ruta antes de confirmar. **Seguir probando** mantiene la copia portátil.

La instalación es para tu cuenta, en `%LOCALAPPDATA%\ZenithView`. No cambia las aplicaciones
predeterminadas. Ambas modalidades guardan los ajustes en tu perfil. El ejecutable no tiene
certificado Authenticode. El canal de actualizaciones tiene su propia firma.

## Primeros pasos

![Inicio de ZenithView con el paisaje de montaña y las opciones Abrir archivo e Instalar](docs/inicio.png)

Las estrellas de la bienvenida tintinean al ritmo de las pantallas de actualización.
El brillo cambia menos en las grandes. La animación se detiene al minimizar, abrir un
archivo o desactivar los efectos de animación de Windows.

Abre **ZenithView.exe** desde la carpeta completa. Pulsa **Abrir archivo** o arrastra una foto, un vídeo o un archivo de audio.
Las fotos y los vídeos comparten una barra flotante. Las flechas, miniaturas,
pantalla completa y **Más opciones** (⋮) conservan su posición al cambiar de formato. El botón de
velocidad ocupa el lugar de Información. El tamaño mínimo es de **528 × 297 píxeles**
al 100 % de escala de Windows. Así cabe una imagen 16:9 completa con la barra en una fila.
Puedes cambiar el tamaño desde las cuatro esquinas, incluida la que está junto a la X.
Las fotos dejan libres los dos laterales. Para navegar, usa la barra inferior, las miniaturas o el teclado.
El visor usa el mismo fondo gris **#141414** en los márgenes y al cambiar de archivo.
Mientras se carga un vídeo, ese fondo cubre el reproductor hasta el primer fotograma.
Las franjas que forman parte de la imagen original se conservan.

En **Más → Fijar siempre encima** puedes mantener la ventana delante de otras aplicaciones.
También tienes la opción al hacer clic derecho. La marca se conserva al pasar de foto a
vídeo en esa ventana. Vuelve a pulsarla para quitarla o cierra la ventana.

Pulsa el **porcentaje** de una foto ajustada para verla al 100 %. Desde cualquier otra
ampliación, el mismo botón vuelve a centrar y encajar la foto. El movimiento frena al final
y dura 180 ms. La rueda permite tomar el control durante la transición.

Haz **clic derecho** sobre una foto o un vídeo, o pulsa **Más (···)** a la izquierda de minimizar.
Ambos abren el mismo menú y siguen el modo claro u oscuro de las aplicaciones de Windows.
En sistemas sin soporte para menús oscuros o con alto contraste se respeta el menú nativo.
Al ocultar la cabecera, los botones de ventana dejan ver la foto entre los iconos.

En **Más → Color de acento** elige una de las nueve muestras o abre **Personalizado…**.
Puedes pegar un hexadecimal como `#FF4017`, usar tres dígitos como `#F81` o abrir la paleta.
El prefijo `#` es opcional. **Aplicar** guarda el color en esta edición del visor.
**Naranja ZenithView** (`#FF4017`) es el predeterminado. **Azul cielo** (`#9CDAFA`) sigue disponible.
Al actualizar se conserva el color guardado. Los controles eligen el contraste del texto y los iconos
automáticamente. El acento se aplica también al progreso, al volumen activo y a la miniatura
seleccionada. **Más** permite cambiarlo incluso antes de abrir un archivo.

**Copiar** (Ctrl+C) copia
la imagen a resolución completa con el giro y el espejo aplicados. En vídeo copia el archivo
original para pegarlo en una carpeta o adjuntarlo. **Información** (I) muestra el panel lateral.
Su botón **Copiar** copia los datos como texto. Las fotos muestran los datos EXIF disponibles.
En vídeo se muestran dimensiones, duración, códecs, frecuencia y datos de grabación cuando existen.

### Ver fotos de subcarpetas

En **Más (···) → Ver fotos de subcarpetas…**, elige una carpeta y pulsa **Ver fotos**.
También puedes pulsar **Ctrl+L** en el selector, pegar una ruta local o de red y pulsar
**Intro** para entrar en ella. La carpeta principal puede estar vacía.

El selector empieza en la carpeta de la foto o del vídeo que estás viendo, incluso al
navegar por varias subcarpetas. Si la foto está en un móvil, usa su carpeta en el dispositivo
cuando Windows la ofrece. Desde la bienvenida, sin una carpeta disponible o al abrir una
copia de la caché de Internet, empieza en la raíz de la unidad de Windows (normalmente `C:\`).
El reproductor de música mantiene su propia lista y omite esta opción.

La búsqueda reúne las fotos de la carpeta y de todos sus niveles en una sola tira.
Empieza por las fotos de cada carpeta y recorre las subcarpetas en orden natural.
Omite los vídeos, los elementos ocultos o del sistema y los enlaces a otras carpetas.
Con **Av Pág** y **Re Pág** pasas de una carpeta a la siguiente sin cerrar el visor.
La cabecera muestra la carpeta de origen y el contador. Las nuevas fotos se añaden al final
durante la búsqueda. Si no hay fotos, se conserva lo que estabas viendo.

**Esc** cancela la búsqueda y conserva las fotos encontradas. En **Más → Salir de la vista
de subcarpetas** vuelves a la carpeta de la foto actual. Abrir otro archivo normalmente
también desactiva la vista. No se guarda esta opción al cerrar ZenithView.

Para un móvil, elige su almacenamiento desde **Este equipo** si Windows lo muestra y permite
leer las fotos. En las carpetas de dispositivos sin ruta de disco, el visor solicita las fotos
en memoria y ofrece una vista de solo lectura. Al salir vuelves a la bienvenida.

### Girar y voltear

**L** y **R** giran 90° a la izquierda y a la derecha. **H** intercambia la izquierda y la
derecha de lo que ves, incluso en fotos verticales. Los comandos del menú hacen lo mismo.
**Ctrl+Z** deshace el último cambio en el archivo abierto. El recorte conserva sus opciones de guardado.

- En JPEG se modifica la orientación EXIF. En PNG, BMP y TIFF de una sola imagen se
  transforman los píxeles en el formato original. Se comprueba que la nueva foto se abre y
  conserva tamaño, profundidad y formato antes de sustituir la anterior. Para deshacer se
  conserva temporalmente el archivo anterior en la misma carpeta con extensión .undo.
- En **MP4, MOV y M4V compatibles**, **H sustituye el vídeo original** en la misma ruta.
  Los fotogramas se codifican en HEVC sin pérdida con el espejo incorporado. La extensión
  se conserva y el archivo puede crecer bastante. Se necesita espacio temporal para ambos.
  Antes de sustituirlo se comprueban todos los fotogramas decodificados y las pistas de
  audio copiadas. Si cancelas o la verificación falla, el original queda intacto.
  Al terminar se recuperan la posición y la pausa. Se elimina el respaldo temporal.
  **Ctrl+Z** vuelve a invertir los fotogramas sin pérdida mientras sigues en ese vídeo.
  El códec, la compresión y algunos metadatos o carátulas pueden cambiar.
- Los giros de vídeo modifican únicamente los 36 bytes de orientación en archivos con una
  sola pista de vídeo compatible. En 3GP y 3G2 también el espejo usa la orientación,
  que algunos visores pueden interpretar como un giro de 180°.
- Con un formato incompatible puede aparecer **Solo vista**. Por ejemplo, los GIF animados,
  TIFF de varias páginas y MKV conservan el original. Un error de escritura se indica en pantalla.

**Si un vídeo anterior ya se ve bien en ZenithView y sale girado en otro visor**, usa
**Más → Fijar el espejo actual sin pérdida**. Aparece al detectar una marca de espejo
en MP4, MOV o M4V y graba lo que ves en el propio vídeo. H invertiría el espejo otra vez.

**Más → Guardar copia compatible** permite exportar por separado la imagen que ves.
Se conserva la extensión, se copian las pistas de audio y subtítulos y se omiten las
carátulas y pistas de datos auxiliares. La copia necesita un nombre nuevo. Se puede cancelar.

- **Alta compatibilidad · H.264** codifica a calidad alta en 8 bits 4:2:0. Puede perder
  detalle y no preserva la profundidad del vídeo HDR.
- **Sin pérdida · HEVC** conserva el formato de píxel si es compatible. Compara el número
  de fotogramas y las huellas SHA-256 de los píxeles transformados y de la copia
  decodificada antes de entregarla. Puede ocupar varias veces el tamaño original.

El espejo en los fotogramas y las copias requieren FFmpeg con libx264 y libx265 en Archivos de programa,
en la carpeta ffmpeg o ffmpeg\bin. La reproducción y los cambios por orientación funcionan sin FFmpeg. ZenithView
no incluye ese programa. Cada servicio de mensajería puede recomprimir lo que recibe.

### Miniaturas y controles

Pulsa **B** o el botón de miniaturas para abrir o cerrar la tira. La elección se comparte
entre fotos y vídeos al navegar, al abrir directamente un archivo y al volver a iniciar el visor.
Las demás ventanas adoptan el cambio cuando vuelven a estar activas. La carpeta debe tener
al menos dos archivos compatibles. La ocultación temporal durante la reproducción conserva
la preferencia. La tira se desliza durante 180 ms en
ambos sentidos y frena al final. Al invertir la dirección parte de su posición actual.
Al ocultarla se conservan hasta 72 miniaturas de la carpeta para reutilizarlas al volver a abrir.
En vídeo se mueve una única capa opaca de altura constante sobre el reproductor.
Las etiquetas de navegación muestran **Re Pág** y **Av Pág** en ambos modos.
Al pasar de foto a vídeo los controles se muestran desde el primer fotograma de la barra.
Mientras se reproduce un vídeo, tras tres segundos sin actividad queda solo la línea de progreso
al pie de la ventana. La bajada dura 180 ms. Al mover el ratón o pausar, la línea se desvanece
abajo en 50 ms. Después, la línea y los botones aparecen juntos en su posición final con un
fundido de 100 ms, sin desplazarse hacia arriba.
La imagen del vídeo conserva su tamaño durante el movimiento de los controles.
En vídeo y audio, las barras de volumen y de reproducción comparten el mismo acento
y grosor, ajustado a píxeles enteros según la escala de Windows.
El tramo de volumen tiene un borde claro por debajo, como la línea de reproducción.
La bolita conserva su contorno completo.
Al silenciar, el altavoz se pone rojo. La barra y el indicador conservan el nivel en gris oscuro.
El selector y el teclado ofrecen
0,5×, 1×, 1,25×, 1,5× y 2×.

Suelta el ratón sobre el mismo botón para activarlo. Para cancelar, suelta fuera o pulsa **Esc**.
Al pasar el ratón por la línea de tiempo, la zona se ilumina y verás el tiempo señalado
de inmediato. Tras una breve pausa aparece una miniatura sin interrumpir la reproducción.
La barra permanece visible mientras dejes el puntero sobre la línea. El visor genera la
miniatura en memoria. Al mover el ratón rápidamente, la miniatura sigue al puntero
y conserva el último fotograma hasta recibir el nuevo. El tiempo siempre corresponde
a la posición del puntero, aunque el fotograma tarde en cargar o falte espacio para mostrarlo.

Al pulsar la línea de tiempo, la reproducción se pausa y salta de inmediato al punto elegido.
El indicador tiene el mismo tamaño que el del volumen. Crece mientras mantienes pulsado el
ratón y conserva el brillo bajo el puntero. Arrastra para ajustar la posición y suelta para
continuar desde ahí. Si ya estaba en pausa, seguirá en pausa.
**Esc** cancela el desplazamiento y recupera la posición anterior. El volumen se puede ajustar
durante la reproducción.

### Escuchar audio

Arrastra un archivo o pulsa **Ctrl+O** y elige **Audio**. Se admiten MP3, WAV, WAVE,
AIFF, AIF, AIFC, FLAC, M4A, AAC, OGG, OGA, Opus, WMA y CAF. El visor muestra el título
y el artista cuando están disponibles. Pulsa **I** para ver los detalles.

En una misma carpeta, **Re Pág** y **Av Pág** recorren las fotos y los vídeos juntos
o solo la música, según el archivo que abras. **B** muestra u oculta la lista de canciones
sin cambiar las miniaturas de la galería. Pulsa una fila para escucharla o arrástrala para
cambiar el orden de la sesión. Los nombres de los archivos se conservan.
En listas largas, usa la rueda o arrastra el indicador de la derecha para desplazarte.
Pulsa por encima o por debajo del indicador para avanzar una página en esa dirección.
**Esc** cancela el arrastre y recupera la posición anterior de la lista.

El vinilo gira con la pista y muestra su carátula si Windows puede leerla. Si no hay
carátula se ve el paisaje de ZenithView. El puntero conserva la flecha normal sobre el disco.
Al arrastrarlo, la reproducción se pausa. Suéltalo para continuar desde esa posición. En **⋮** puedes
desactivar las ondas y el tintineo de las estrellas.

Al terminar una pista se reproduce la siguiente. **Aleatorio** recorre la lista sin
repeticiones y permite retroceder por el historial. **Repetir** alterna entre desactivado,
toda la lista y una canción. Al llegar al final con la repetición desactivada, el reproductor
se detiene. Si pulsas **Av Pág** puedes pasar de pista incluso al repetir una canción.

Pulsa **Compactar** junto a los tres puntos para dejar el reproductor encima de las
demás ventanas. La primera vez aparece centrado en el borde superior del área de trabajo.
El mini tiene un borde fino y prescinde de la sombra de la ventana normal.
Arrastra desde el tiempo o cualquiera de los botones para moverlo en horizontal. Al soltar,
ZenithView recuerda esa posición para la próxima vez que lo compactes, incluso si cambia
la resolución. Arrastra la línea superior para avanzar o retroceder. En modo compacto,
la línea se mantiene fina y sin brillo bajo el puntero, incluso al arrastrar.
En **⋮** puedes volver a centrarlo, cambiar la velocidad, activar el modo aleatorio o elegir qué repetir.
Con **Esc** o **⋮ → Volver al reproductor completo** recuperas la ventana anterior.

### Actualizaciones de Windows

En **Más → Actualizaciones**, la opción **Buscar al abrir e instalar al cerrar** está activada
de forma predeterminada. A partir de la 1.0.6, ZenithView consulta GitHub a los 5 segundos de
abrirse. Si cierras antes, esa ventana no inicia la consulta. Si durante esos 5 segundos ya
has buscado una versión o la ha buscado otra ventana, se evita la consulta duplicada.
Si el visor sigue abierto, vuelve a comprobarlo cada 24 horas.

La búsqueda, la descarga y la verificación automáticas se hacen en silencio. Puedes cerrar
la ventana mientras se descarga la actualización. El asistente termina en segundo plano,
espera a que cierres la última ventana de esa copia, instala la versión verificada y sale.
ZenithView mostrará el nuevo número de versión la próxima vez que lo abras.

**Buscar actualizaciones** funciona de inmediato. Si hay una descarga lista, abre el panel
para elegir cuándo instalarla. Si buscas una versión nueva manualmente, el visor pide permiso
antes de descargarla. La edición de prueba se mantiene separada.

El panel de una actualización lista ofrece dos opciones.

- **Reiniciar ahora** actualiza solo ZenithView y vuelve a abrir la foto o el vídeo en curso.
  En vídeo recupera la posición y la pausa. Si hay más ventanas de esa copia, ciérralas primero.
  El archivo se comunica entre procesos locales y se omite si ya no está disponible.
- **Al cerrar** aplica la versión al cerrar la última ventana de esa copia y deja el visor cerrado.

En ambos casos se conservan las preferencias y las asociaciones.

La comprobación manual se muestra en un panel fijo dentro del visor, con el acento elegido.
Usa **Intro** para pulsar el botón seleccionado y **Esc** para cerrar el panel. Si hay una
versión nueva, elige **Descargar** para autorizarla. Ocultar el progreso después de autorizar
la descarga deja que termine en segundo plano. El progreso muestra el porcentaje por paquete
cuando el servidor indica el tamaño y los KB recibidos en caso contrario. El visor anuncia
la verificación y avisa cuando la versión está lista. Los avisos de recuperación tras el
cierre se muestran al volver a abrir ZenithView. La animación de las estrellas, las ondas
y los símbolos respeta la opción de efectos de animación de Windows.

La versión estable la determina el manifiesto firmado de la rama **windows-updates**
de K320X/ZenithView. Subir código o crear una etiqueta por sí solo no actualiza a nadie.
El asistente consulta el canal público por HTTPS sin instalar Git ni iniciar sesión.
La consulta no incluye los nombres de las fotos o vídeos.
Cada versión tiene una ruta de descarga propia. El visor usa la versión que indica el
manifiesto firmado y comprueba la huella SHA-256 antes de extraer cada paquete.
Si el motor multimedia coincide se descarga solo el paquete de la aplicación.
También se puede abrir una compilación completa más reciente sin archivo y pulsar
**Actualizar** para sustituir una instalación anterior.

| Elemento | ZenithView | Edición de prueba |
|---|---|---|
| Ejecutable | `ZenithView.exe` | `ZenithViewPrueba.exe` |
| Carpeta de ajustes e instalación | `%LOCALAPPDATA%\ZenithView` | `%LOCALAPPDATA%\ZenithViewPrueba` |
| Tipos de archivo de Windows | `ZenithView.Image`, `ZenithView.Video` | `ZenithViewPrueba.Image`, `ZenithViewPrueba.Video` |

Cada edición guarda sus preferencias en `settings.ini`. Puedes seguir utilizando Pachiri.
Para volver a tu visor anterior tras haber cambiado las asociaciones, selecciónalo en
**Configuración → Aplicaciones → Aplicaciones predeterminadas**. Si instalaste ZenithView,
puedes quitarlo en **Aplicaciones instaladas**. La desinstalación también retira sus preferencias.

## Qué hace

**Fotos**
- JPEG, PNG, WebP, GIF animado, BMP, TIFF (varias páginas), ICO, HEIC/HEIF y AVIF (en Windows, estos dos con
  las extensiones gratuitas de la Microsoft Store; en Linux vienen incluidos).
- Respeta la orientación EXIF y el perfil de color de la foto.
- Zoom suave, 1:1 real, pantalla completa, tira de miniaturas y panel de información (tamaño, cámara, EXIF…).
- Girar, voltear y recortar. Los giros de JPEG se guardan **sin pérdida** cuando es posible.
- Copiar al portapapeles y enviar a la Papelera.

**Vídeos**
- Prácticamente cualquier formato: MP4, MKV, WebM, MOV, AVI, WMV, TS, MPG… con H.264, HEVC, VP9, AV1 y demás.
- Si falla la reproducción de un MOV o MP4 y la cabecera indica que faltan datos al final
  del archivo, ZenithView avisa de que el vídeo está incompleto.
- Decodificación por la tarjeta gráfica cuando es fiable.
- Varias pistas de audio y subtítulos (los del idioma del sistema se eligen solos; también carga `.srt` externos).
- Zoom y desplazamiento como en las fotos, velocidad de reproducción, fotograma a fotograma y volumen que se
  recuerda.
- Fotos y vídeos de una misma carpeta se recorren seguidos, con la tira de miniaturas también en los vídeos.

## Atajos

| Fotos | | Vídeos | |
|---|---|---|---|
| ← → | Anterior / siguiente | Espacio | Reproducir / pausa |
| Re Pág / Av Pág | Anterior / siguiente | ← → | −5 s / +5 s (Ctrl: 30 s, Mayús: 1 s) |
| Inicio / Fin | Primera / última | ↑ ↓ | Volumen |
| L / R / H | Girar / voltear | L / R / H | Girar / voltear |
| I | Información | I | Información |
| C | Recortar | S / A | Cambiar subtítulos / audio |
| Ctrl+C | Copiar imagen | Ctrl+C | Copiar archivo de vídeo |
| T | Fondo de transparencia | M | Silenciar |
| | | , . | Fotograma anterior / siguiente |
| Ctrl+Z | Deshacer giro o espejo | Ctrl+Z | Deshacer giro o invertir de nuevo |
| Ctrl+Mayús+S | Exportar cambios de vista | Mayús + , . | Más lenta / más rápida |
| | | Re Pág / Av Pág | Archivo anterior / siguiente |
| Clic | Mostrar / ocultar barra | Clic / doble clic | Pausa / pantalla completa |
| Clic derecho | Menú | Clic derecho | Menú |

En los dos modos: **rueda** o **+ −** zoom (en vídeos, la rueda sobre la barra cambia el volumen),
**arrastrar** para moverte con zoom, **0** ajustar a la ventana, **1** tamaño real, **B** miniaturas,
**F** pantalla completa, **Supr** solicitar confirmación para eliminar, **Ctrl+O** abrir, **Ctrl+E** mostrar en la carpeta y
**Esc** salir.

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
propia como `zenith-v1.0.7` para evitar colisiones con las etiquetas de Pachiri.

Prepara un único commit en windows-updates con stable.txt, app.zip, runtime.zip
y .gitattributes. Publica primero la etiqueta de ese commit con el nombre
`windows-x64-1.0.7` para la versión 1.0.7, sustituyendo el número en cada entrega.
Comprueba que ambos ZIP de esa etiqueta se pueden descargar y coinciden con las huellas
firmadas. Después avanza la rama windows-updates hasta el mismo commit. Conserva las etiquetas
anteriores para las descargas pendientes. Nunca reutilices un número de versión.

El manifiesto y los paquetes son los únicos archivos de actualización. Las claves privadas
y los ajustes locales quedan fuera del repositorio.

## Incorporar nuevas versiones de Pachiri

La rama de trabajo es `main`. El remoto `upstream` apunta al repositorio de DustHandler.
Usa `git fetch upstream --tags` y compara la nueva etiqueta con `v1.0.1` antes de integrar cambios en
una rama de prueba. Revisa en especial `src/app_id.h`, `src/version.h`, los recursos de Windows,
el instalador y las dependencias. Compila las dos ediciones, repite las pruebas y verifica la navegación
entre fotos y vídeos. Las actualizaciones del proyecto original se incorporan de forma manual.

## Licencia

ZenithView conserva la [licencia GPL-3.0-or-later](LICENSE) de Pachiri.
Las bibliotecas de vídeo tienen sus propias condiciones, recogidas en los
[avisos de terceros](THIRD_PARTY_NOTICES.md). El código original y el proceso de compilación de
Linux siguen disponibles en [Pachiri 1.0.1](https://github.com/dusthandler/Pachiri/tree/v1.0.1).
