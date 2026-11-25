# C-LMU 1.0.0 — Guía de usuario

## 1. Instalación

Necesitas Windows de 64 bits y Le Mans Ultimate instalado. Utiliza LMU en modo ventana o ventana sin bordes si quieres ver los overlays sobre el simulador.

1. Extrae el ZIP completo en una carpeta propia con permisos de escritura, por ejemplo Documentos/C-LMU.
2. Mantén juntos LMUBroadcast.exe, manifest.md y la carpeta fonts.
3. Inicia LMU y entra en una sesión. Abre LMUBroadcast.exe.
4. En Connection, comprueba el estado de Shared Memory y la conexión. Si es necesario, pulsa Reconnect.

No copies archivos a la carpeta de plugins del simulador: esta distribución usa el lector de memoria compartida incorporado. El modo predeterminado data_source "rest" utiliza el lector híbrido, con Shared Memory para los datos y REST para las órdenes de cámara y replay. Si el ejecutable no arranca por falta de bibliotecas de Microsoft, instala el redistribuible Visual C++ x64 desde el sitio oficial de Microsoft.

## 2. Realización

En Windows puedes abrir Drivers, Incidents, Camera, Autopilot y Replay. Autopilot controla la selección autónoma de pilotos y cámaras. Puedes seleccionar un piloto manualmente o volver a la selección automática. El modo autónomo puede activar repeticiones de accidentes cuando se cumplen los filtros de gravedad configurados. También puedes solicitar una repetición manual.

## 3. Gráficos de retransmisión

Abre Overlays y activa individualmente los gráficos que quieras, o pulsa Enable all.

| Gráfico | Información |
|---|---|
| Race status | Sesión, banderas, tiempo restante |
| Timing tower | Top 5 general o por categoría; también rotación de clases y clase enfocada |
| On Camera | Dorsal, piloto, equipo, posición, vueltas, intervalos, velocidad y energía o combustible cuando hay datos |
| Live / Replay | DIRECTO, REPETICIÓN o TRANSICIÓN |
| Battle for position | Lucha entre pilotos consecutivos de la misma categoría, si hay un intervalo fiable |
| Fastest lap | Nueva mejor vuelta de categoría durante ocho segundos, si se ha observado su realización |
| Pit stop | Piloto enfocado en boxes |

Activa Edit layout para mover los gráficos. Desactívalo para bloquearlos y ocultar la decoración. Always on top mantiene las ventanas delante. Autonomous mode only limita los gráficos de datos al modo autónomo; desactívalo si los quieres también durante la operación manual. Live / Replay es independiente de ese filtro.

Background opacity permite ajustar el fondo de 0 a 100% sin reiniciar. Las cabeceras y los datos permanecen visibles. El modo Edit layout es opaco. Si el menú indica fallback, Windows está usando una ventana opaca.

On Camera settings tiene una escala de 70 a 150%, una opacidad propia opcional y Reset On Camera position. La barra es horizontal y puede situarse libremente. Reset layout recupera la disposición inicial de todos los gráficos. Los datos desconocidos se omiten o se muestran como --; no son valores estimados.

## 4. Configuración y actualización

El programa guarda config.json e imgui.ini en su carpeta. Conserva una copia de estos archivos antes de actualizar a otra versión. Extrae la nueva versión en una carpeta separada y copia los ajustes si deseas reutilizarlos. No borres los originales hasta comprobar que todo funciona.

## 5. Si algo no funciona

- Si faltan datos, revisa Connection y pulsa Reconnect con LMU abierto en una sesión.
- Si no puedes controlar la cámara, revisa REST. El lector híbrido requiere una identidad de piloto verificada para enviar órdenes.
- Si los overlays quedan detrás, comprueba Always on top y el modo de pantalla de LMU.
- Si no ves los overlays, comprueba que estén activados, que haya datos actuales y que Autonomous mode only coincida con el modo de realización.
- Si el fondo no es transparente, desactiva Edit layout y revisa el indicador de composición del menú Overlays.
- Los gráficos de datos en directo se ocultan durante las repeticiones gestionadas por C-LMU; la indicación Live / Replay permanece disponible.

Para informar de un problema indica la versión, la versión de LMU, el modo de pantalla, qué estabas haciendo y qué ocurrió. Si se trata de repeticiones, utiliza el diagnóstico del panel Replay y adjunta el TSV resultante tras revisar su contenido. No compartas información personal que no sea necesaria. Las pruebas automatizadas no sustituyen la prueba en una carrera real; las actualizaciones de LMU pueden afectar a la compatibilidad.

## 6. Manifiesto

C-LMU nace de la colaboración entre Ñ4D2, Geriatric Ñ, Kalendas e IBER. Lee manifest.md o utiliza Manifiesto en el menú del programa. Comparte tus sugerencias con las comunidades responsables.

Las carreras fueron la excusa. La amistad fue el resultado.
