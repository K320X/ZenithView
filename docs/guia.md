# Guía de ZenithView para Windows

[Portada](../README.md) · [Descargas](https://github.com/K320X/ZenithView/releases) · [Zenith Backup](#zenith-backup-para-iphone) · [Subcarpetas](#ver-fotos-de-subcarpetas) · [Edición](#girar-y-voltear) · [Música](#escuchar-audio) · [Actualizaciones](#actualizaciones-de-windows) · [Atajos](#atajos)

## Instalación y uso portátil

ZenithView funciona en Windows 10 y 11 de 64 bits. Las actualizaciones requieren .NET Framework 4.8.
Descarga el ZIP para Windows x64 desde [la última versión publicada](https://github.com/K320X/ZenithView/releases/latest).

1. Extrae el ZIP completo en una carpeta donde puedas escribir.
2. Abre **ZenithView.exe**. El visor funciona con todas sus herramientas desde esa carpeta.
3. Si quieres tenerlo en Inicio y en «Abrir con», pulsa **Instalar ZenithView**. Verás
   la ruta antes de confirmar. **Seguir probando** mantiene la copia portátil.

La instalación es para tu cuenta, en `%LOCALAPPDATA%\ZenithView`. No cambia las aplicaciones
predeterminadas. Ambas modalidades guardan los ajustes en tu perfil. El ejecutable no tiene
certificado Authenticode. El canal de actualizaciones tiene su propia firma.

## Primeros pasos

![Inicio de ZenithView con el paisaje de montaña y Abrir archivo, Abrir Zenith Backup e Instalar ZenithView](inicio.png)

Las estrellas de la bienvenida tintinean al ritmo de las pantallas de actualización.
El brillo cambia menos en las grandes. La animación se detiene al minimizar, abrir un
archivo o desactivar los efectos de animación de Windows.

Abre **ZenithView.exe** desde la carpeta completa. Pulsa **Abrir archivo** o arrastra una foto, un vídeo o un archivo de audio.

Al hacer doble clic en un archivo desde el explorador, ZenithView se comporta según el tipo de archivo.

- **Foto.** Cada foto se abre en una ventana nueva.
- **Vídeo.** El nuevo vídeo sustituye al anterior y empieza desde el principio. Para abrirlo en otra
  ventana, mantén pulsada **Mayús** al hacer doble clic hasta que se abra. Si tienes varios vídeos,
  el siguiente doble clic normal usa la última ventana de vídeo que activaste.
- **Música.** La nueva canción sustituye a la anterior incluso con **Mayús** pulsada.

Si una ventana está exportando un vídeo, la exportación continúa y el nuevo vídeo se abre aparte.
Para elegir una ventana concreta, arrastra el vídeo a ella o usa **Ctrl+O** desde esa ventana.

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

## Zenith Backup para iPhone

Abre **Zenith Backup.exe** o elige **Abrir Zenith Backup** en la bienvenida o en **Más**.
Puedes cerrar el visor y seguir usando Backup. Si actualizas desde la 1.0.10, abre el visor actualizado
una vez para que prepare el nuevo ejecutable. En modo portátil, conserva juntos los archivos del ZIP.

1. Conecta el iPhone por USB, desbloquéalo y permite el acceso. Al reconocerlo por primera vez,
   Backup te pedirá un perfil y una carpeta local NTFS. Cada teléfono puede tener su propio destino.
2. En **Fototeca** puedes abrir y marcar elementos mientras se lee la lista. Con **Ctrl** y arrastre
   seleccionas un bloque. Si empiezas sobre un elemento marcado, quitas marcas. También puedes visitar
   **Resumen**, **Historial** y **Ajustes**. Espera al final de la lectura para copiar o eliminar.
3. En **Resumen**, **Solo nuevos** omite lo ya importado. **Recuperar faltantes** busca también
   copias que ya no están en el PC. **Completa** vuelve a comprobar toda la selección disponible.
   Consulta **Historial** para revisar el resultado.

Windows muestra los archivos que el iPhone expone por USB. El total puede diferir del de Fotos.
Los filtros de posibles capturas o grabaciones son estimaciones. Revisa las fotos una por una
antes de borrar. La copia de fotos y vídeos no sustituye a una copia completa del teléfono.

### Copia automática

En **Ajustes**, activa **Iniciar Zenith Backup con Windows** para arrancar solo Backup minimizado.
Activa también **Copia automática por USB** en el perfil del iPhone que quieras copiar. Si ese teléfono
ya está conectado al iniciar sesión, Backup comprobará los archivos nuevos. Si Windows pide acceso,
desbloquéalo. Ambas opciones son voluntarias. Ninguna elimina archivos automáticamente.

### Eliminar del iPhone

Al terminar el listado, selecciona los archivos y pulsa **Eliminar**. Comprueba los nombres, cuántos
no constan como copiados al PC y si hay archivos asociados. El historial y el tamaño de una copia
no garantizan que puedas abrirla. Revisa el archivo del PC antes de continuar.

**El borrado por USB puede ser irreversible.** No cuentes con recuperar el archivo desde «Eliminado».
Si usas Fotos en iCloud, el borrado puede afectar a otros dispositivos. Cancelar es la opción inicial.
Para continuar debes marcar la casilla de confirmación y pulsar la acción de eliminar.
Si la conexión se interrumpe, revisa qué queda en el teléfono antes de repetir. La versión 1.1.1
se ha probado con borrados simulados. Para la primera prueba usa una foto prescindible sin editar.

### Descargar música al ordenador

En **Música**, elige los MP3 o WAV que quieras copiar al PC. Esta sección solo descarga archivos
locales accesibles en el iPhone. No sincroniza, añade ni elimina canciones. Requiere el servicio USB
de Apple y Node.js x64 instalado en Archivos de programa. Cierra iTunes antes de usarla.

## Herramientas del visor

### Imprimir una foto

Haz clic derecho en la foto y elige **Imprimir…**. También puedes pulsar **Ctrl+P**
o entrar por **Más (···)**. La vista previa muestra la hoja y el tamaño que tendrá
la foto, en milímetros. ZenithView elige **Vertical** u **Horizontal** según cómo
se ve la imagen, incluso si la has girado. Puedes cambiar la orientación de la
hoja sin girar la foto. Si la impresora rechaza el cambio, la vista previa conserva
la orientación disponible y se mantiene tu elección al pasar a otra impresora.
En papel cuadrado ambas orientaciones son equivalentes. Cada foto empieza con su
propia orientación automática.

Elige la impresora, el papel y las copias. **Ajustar al papel** centra la foto
completa en el área imprimible. Si eliges **Hasta 10 × 15 cm**, por ejemplo,
ningún lado supera esas medidas. Se conserva la proporción y pueden quedar márgenes.
**Opciones avanzadas…** abre los ajustes del controlador de Windows para esta impresión.

Pulsa **Imprimir** cuando la vista previa esté a tu gusto. Una impresora virtual
puede pedirte dónde guardar el archivo. **Esc** permite salir sin imprimir antes
de confirmar. Si el trabajo ya se ha enviado, revisa la cola de Windows.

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
En vídeo y audio, las barras de volumen y de reproducción comparten el mismo color de acento.
En la vista completa también tienen el mismo grosor, ajustado a la escala de Windows.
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

Si ya estás escuchando música, haz doble clic en otra canción para sustituir la que suena
en la misma ventana. La nueva empieza desde el principio, incluso si la anterior estaba
en pausa. Se conservan el volumen y el modo compacto. Al abrir una canción de otra carpeta
se carga su lista. Puedes seguir viendo fotos o vídeos sin interrumpir la música.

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
la línea se mantiene fina, sin bola ni brillo bajo el puntero, incluso al arrastrar.
La parte inferior de la barra de volumen conserva su borde claro.

![Modo compacto de ZenithView con el progreso en la parte superior](compacto.png)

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

Cada edición guarda sus preferencias en `settings.ini`.
Para volver a tu visor anterior tras haber cambiado las asociaciones, selecciónalo en
**Configuración → Aplicaciones → Aplicaciones predeterminadas**. Si instalaste ZenithView,
puedes quitarlo en **Aplicaciones instaladas**. La desinstalación también retira sus preferencias.

## Formatos y funciones

**Fotos**
- JPEG, PNG, WebP, GIF animado, BMP, TIFF (varias páginas), ICO, HEIC/HEIF y AVIF.
  En algunos equipos necesitarás instalar las extensiones de imagen correspondientes de Microsoft Store.
- Respeta la orientación EXIF y el perfil de color de la foto.
- Zoom suave, 1:1 real, pantalla completa, tira de miniaturas y panel de información (tamaño, cámara, EXIF…).
- Girar, voltear y recortar. Los giros de JPEG se guardan **sin pérdida** cuando es posible.
- Copiar al portapapeles y enviar a la Papelera.

**Vídeos**
- Reproduce MP4, MKV, WebM, MOV, AVI, WMV, TS y MPG con códecs como H.264, HEVC, VP9 y AV1.
- Si falla la reproducción de un MOV o MP4 y la cabecera indica que faltan datos al final
  del archivo, ZenithView avisa de que el vídeo está incompleto.
- Decodificación por la tarjeta gráfica cuando es fiable.
- Varias pistas de audio y subtítulos (los del idioma del sistema se eligen automáticamente). También puedes cargar archivos `.srt` externos.
- Zoom y desplazamiento como en las fotos, velocidad de reproducción, fotograma a fotograma y volumen que se
  recuerda.
- Fotos y vídeos de una misma carpeta se recorren seguidos, con la tira de miniaturas también en los vídeos.

**Música**
- Consulta los [formatos de audio, la lista de reproducción y el modo compacto](#escuchar-audio).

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
| Ctrl+P | Vista previa e impresión | , . | Fotograma anterior / siguiente |
| Ctrl+Z | Deshacer giro o espejo | Ctrl+Z | Deshacer giro o invertir de nuevo |
| Ctrl+Mayús+S | Exportar cambios de vista | Mayús + , . | Más lenta / más rápida |
| | | Re Pág / Av Pág | Archivo anterior / siguiente |
| Clic | Mostrar / ocultar barra | Clic / doble clic | Pausa / pantalla completa |
| Clic derecho | Menú | Clic derecho | Menú |

En foto y vídeo, cambia el zoom con la **rueda** o **+ −** y arrastra para desplazarte cuando hayas ampliado la imagen.
En vídeo, la rueda sobre la barra controla el volumen. Pulsa **0** para ajustar a la ventana, **1** para el tamaño real,
**B** para las miniaturas y **F** para la pantalla completa. Usa **Ctrl+O** para abrir, **Ctrl+E** para mostrar en la carpeta,
**Supr** para pedir confirmación antes de eliminar y **Esc** para salir.

La confirmación muestra el nombre del archivo dentro del visor. **Cancelar** tiene el foco
inicial. Si pulsas **Esc** o **Intro** sin cambiar la selección, conservas el archivo.
En unidades sin Papelera, el borrado puede ser definitivo. Si abres otra canción mientras
decides si borrar la anterior, se cancela la confirmación.

## Créditos de las capturas

La bienvenida y el resumen de Backup corresponden a ZenithView 1.1.1. El iPhone, el perfil y los archivos del resumen son simulados.

Las cinco capturas de la galería y el reproductor de la [portada](../README.md) muestran la interfaz de
ZenithView 1.0.7 para Windows, renderizada con archivos de ejemplo. Los títulos, álbumes y artistas son ficticios.

La galería incluye siete fotografías publicadas con [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).
De izquierda a derecha aparecen las siguientes obras.

| Fotografía | Autoría |
| --- | --- |
| [Mountains, sunset, clouds, silhouette](https://commons.wikimedia.org/wiki/File:Mountains-sunset-clouds-silhouette_%2823958528099%29.jpg) | Pixel.la |
| [Landshuter Europahütte](https://commons.wikimedia.org/wiki/File:Landshuter_Europah%C3%BCtte_%28Unsplash%29.jpg) | Wolfgang Lutz |
| [Turquoise mountain lake](https://commons.wikimedia.org/wiki/File:Turquoise_mountain_lake_%28Unsplash%29.jpg) | Volker Schnäbele |
| [Early evening at Alps](https://commons.wikimedia.org/wiki/File:Early_evening_at_Alps.jpg) | Aleš Krivec |
| [Clouds over the mountains and lake](https://commons.wikimedia.org/wiki/File:Clouds_over_the_mountains_and_lake_%28Unsplash%29.jpg) | Sebastien Gabriel |
| [Mountains at Dusk](https://commons.wikimedia.org/wiki/File:Mountains_at_Dusk.jpg) | Kanenori |
| [Sunset in the Dolomites](https://commons.wikimedia.org/wiki/File:Sunset_In_The_Dolomites_%28184317415%29.jpeg) | Valeriy Shcherbina |

Las dos últimas fotografías también aparecen como carátulas en los ejemplos de audio.

El fotograma y la vista previa del vídeo pertenecen a la secuencia de la
[aurora vista desde la Estación Espacial Internacional](https://svs.gsfc.nasa.gov/31375/),
de la Earth Science and Remote Sensing Unit del NASA Johnson Space Center.
