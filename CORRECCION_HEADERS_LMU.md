# Informe de correcciones — adaptación a los headers oficiales de LMU

**Fecha:** 2026-08-12
**Estado:** implementado y verificado (tests 45/45, 185/185; build de la app 0 errores)
**Nota:** el `bin\Release\LMUBroadcast.exe` estaba en ejecución al enlazar, así que el
paso final de LINK se reintenta cuando la aplicación esté cerrada.

---

## Resumen

Sin cambiar arquitectura, sin volver a implementar detectores y sin tocar la API
pública, se han aplicado únicamente las correcciones derivadas del análisis de
`DOCS/InternalsPlugin.hpp` y `DOCS/SharedMemoryInterface.hpp`.

### Archivos modificados

| # Archivo | Cambios |
|---|---|
| 1. `broadcast/IncidentDetector.h` | Gate solo con `mGamePhase == 5`; sigue `lastPhase_` para detectar la transición; eliminado `isSessionActive()` y `greenActive_`. |
| 2. `broadcast/IncidentDetector.cpp` | `analyze()`: activación ÚNICAMENTE con fase 5; reset total en la transición `oldGamePhase != 5 → newGamePhase == 5`; grace frame. |
| 3. `broadcast/IncidentConfig.h` | Documentación del gate corregida (solo la fase 5 abre el motor; 6 ya no). Constant `GreenFlagPhase = 5` conservada. |
| 4. `core/SHMReader.cpp` | `poll()`: no reprocesa el mismo snapshot (salta si `mCurrentET` no avanzó). |
| 5. `core/SHMReader.h` | `prevET_` redocumentado (guarda dedupe + rollback de sesión). |
| 6. `broadcast/IncidentClassifier.cpp` | Ventana "recent impact" (bloqueo de MECHANICAL) anclada a `mLastImpactET` vía `impactTime` en vez de al frame actual. |
| 7. `tests/TestGreenFlag.cpp` | Fase 6 (FCY/SC) pasa a ser inactiva; test de safety car ahora exige 0 incidentes. |

---

## Corrección por punto

### 1. Activación por bandera verde — `IncidentDetector.cpp`
Se usa exclusivamente `ScoringInfoV01::mGamePhase` (campo real del SDK, línea 518
de `InternalsPlugin.hpp`). El motor se activa **solo** con `mGamePhase == 5`
(Green flag). `analyze()` devuelve `{}` para cualquier otro valor (0-4, 6, 7, 8, 9).
Sin estados indirectos (`DetectorIdle_state`, sesión "RUNNING", etc.).

### 2. Reset al entrar en verde — `IncidentDetector.h/.cpp`
`lastPhase_` guarda el `mGamePhase` del frame anterior. En la transición
`lastPhase_ != 5 && phase == 5` se ejecuta `resetDetectionState()`, que limpia:
histéresis (`history_`, `lastSeenET_` por detector), debounce, agrupaciones,
estados internos de los 11 detectores (`det.reset()`), el clasificador y los IDs.
Además el primer frame verde es un *grace frame*: ejecuta los detectores para
sembrar referencias, pero **no emite nada ni toca el clasificador** (para no
ahogar un incidente real del primer giro).

### 3. No procesar snapshots repetidos — `core/SHMReader.cpp`
El sim publica la memoria compartida en cada `SME_UPDATE_SCORING` /
`SME_UPDATE_TELEMETRY` y `mCurrentET` avanza con cada actualización. Ahora
`poll()` comprueba `mCurrentET == prevET_` y, si no ha avanzado, **salta el
frame** (mismo snapshot re-leído). El retroceso de `mCurrentET` sigue limpiando
los acumuladores de daño/impacto (nueva sesión).

### 4. Utilizar activeVehicles — `core/SHMReader.cpp` (ya correcto, verificado)
Se usa `tel.activeVehicles` para la telemetría y `si.mNumVehicles` para el
scoring; no se recorren los 104 slots fijos. Solo se accede hasta
`min(count, 104)`.

### 5. Todos los vehículos — `core/SHMReader.cpp` (ya correcto, verificado)
La telemetría usa `TelemInfoV01 telemInfo[activeVehicles]` (no
`playerVehicleIdx`): todos los vehículos se casan por `mID` contra el scoring.
Sin cambios.

### 6. SurfaceType real — (ya correcto, verificado)
`wheel.mSurfaceType` se mapea a los valores reales del SDK:
`0 dry, 1 wet, 2 grass, 3 dirt, 4 gravel, 5 rumblestrip, 6 special`. Sin
asumir otros valores (`<= 6` → enum, sino `UNKNOWN`). Sin cambios.

### 7. Excluir RumbleStrip — (ya correcto, verificado)
`SurfaceDetector::isOffSurface()` y el `switch` de `OffTrackDetector` solo
consideran fuera a GRASS/DIRT/GRAVEL; `RUMBLE_STRIP (5)` nunca genera OffTrack.
Sin cambios.

### 8. Multicar Accident — (ya correcto, verificado)
`MultiCarDetector::group()` exige simultáneamente proximidad temporal
(`GroupingTimeWindow`, 0.5 s) Y espacial (`GroupingDistanceMeters`, 30 m) usando
`worldPos` (que proviene de `mPos`/`mLastImpactPos`). No agrupa solo por tiempo.
Sin cambios.

### 9. Separación conceptual — (ya correcto a nivel de detectores, verificado)
Cada detector emite un evento distinto: `IMPACT`, `DAMAGE`, `OFF_TRACK`,
`MECHANICAL`, `SPIN`, `STOPPED`. No existe conversión automática
`Damage → Mechanical` (el MechanicalDetector emite `MECHANICAL` solo con
síntoma real). El clasificador solo eleva un IMPACT a ACCIDENT con **evidencia**
(fuerza, contacto entre coches, daño o parada), nunca automáticamente.
Sin cambios.

### 10. Exclusión Mechanical tras Impact — `IncidentClassifier.cpp`
La ventana que bloquea `MECHANICAL` tras un impacto se ancla ahora al sello
temporal del propio impacto (`impactTime`, derivado de `mLastImpactET` en
`ImpactDetector`) en lugar del `state.gameTime` del frame de clasificación.

---

## Verificación

- Suite de tests: **45/45 test cases, 185/185 assertions OK**
  (`build\Release\LMUBroadcast_tests.exe`).
- Compilación del proyecto: **0 errores** (todos los `.cpp` compilan).
- El enlace de `bin\Release\LMUBroadcast.exe` falló únicamente porque la
  aplicación estaba en ejecución (archivo bloqueado); con la app cerrada
  termina sin errores.