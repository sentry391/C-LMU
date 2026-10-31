# Informe final (§44) — Refactor del sistema de detección de incidentes

**Proyecto:** LMUBroadcast (plugin para Le Mans Ultimate)
**Alcance:** motor de detección de incidentes (`broadcast/`) + reader de shared memory (`core/`).
**Estado:** implementación completa, 45/45 tests en verde, build de la app con 0 errores.

---

## 1. Resumen ejecutivo

Se ha refactorizado el sistema de detección de incidentes siguiendo la spec de 44
secciones. Los tres pilares del cambio han sido:

1. **Máster de bandera verde**: el motor de incidentes permanece apagado hasta que
   la sesión está efectivamente en pista bajo bandera verde (o FCY/SC). Esto elimina
   de raíz los "incidentes" de pre-sesión, formación, grid, countdown y sesión terminada.
2. **Separación estricta de conceptos**: cada detector emite exactamente un tipo de
   evento primario (impacto, superficie, daño, parado, mecánico, giro, detención
   brusca y bloqueo de rueda); el clasificador decide la categoría final del piloto.
3. **Configuración centralizada**: todos los umbrales y tiempos viven en
   `broadcast/IncidentConfig.h`; ningún detector tiene números mágicos propios.

---

## 2. Arquitectura final del pipeline

```
SHMReader.poll()  ──►  GameState (SdK mGamePhase, mSurfaceType, mDentSeverity, mLastImpact*, etc.)
                            │
                            ▼
                    [Máster de bandera verde]
                    gamePhase == GreenFlagPhase(5) | SafetyCarPhase(6)
                            │  (insertando, reset de estado, grace frame)
                            ▼
     [Primera pasada] 11 detectores independientes (eventos primarios)
                            │
                            ▼
     [IncidentClassifier] Categoría única por piloto: ACCIDENT > OFF_TRACK > MECHANICAL > SPIN
                            │  + modificadores (DAMAGE, STOPPED, SPIN…)
                            ▼
     [IncidentScoreEngine] score / severidad / ReplayPriority
                            │
                            ▼
     [MultiCarDetector] agrupación por tiempo Y distancia
                            │
                            ▼
                    std::vector<Incident>
```

---

## 3. Máster de bandera verde (spec 2–6, 39, 40)

**Detector de verde real:** la señal es `ScoringInfoV01::mGamePhase` del SDK
(`InternalsPlugin.hpp`). Valores:

| `mGamePhase` | Estado                  | Motor de incidentes |
|--------------|-------------------------|---------------------|
| 0            | Pre-sesión              | OFF                 |
| 1–4          | Recon / grid / formation / countdown | OFF    |
| **5**        | **Green flag**          | **ON**              |
| **6**        | **FCY / Safety car**    | **ON** (la sesión sigue en pista) |
| 7            | Stopped                 | OFF                 |
| 8            | Over / sesión terminada | OFF                 |
| 9            | Paused                  | OFF                 |

Implementación en `IncidentDetector::isSessionActive()` (línea 25 de `IncidentDetector.cpp`).

### Transición a verde

Al pasar de inactivo → activo (o en la primera llamada) `IncidentDetector::analyze()`:

1. **`resetDetectionState()`**: limpia `history_`, llama a `reset()` de los 11
   detectores (elimina de una vez histéresis, contadores y referencias sembradas
   durante pre-verde), resetea el clasificador y reinicia los IDs.
2. **Grace frame**: ese primer frame de verde ejecuta la primera pasada de
   detectores (siembra referencias y histéresis con los datos de GREEN), pero
   **devuelve `{}` sin emitir nada y sin tocar al clasificador**.
   - Si se sembrara el clasificador, su cooldown por episodio (6 s) ahogaría un
     accidente real del primer giro — por eso el grace frame se limita a los
     detectores.
   - Un impacto latcheado durante pre-verde queda "consumido" por la histéresis de
     los detectores y nunca se reporta de forma retroactiva.
3. Se registra en el log de diagnóstico únicamente en las transiciones:
   `[IncidentDetection] DISABLED/ENABLED/RESET`.

**Consecuencias en tests:** todos los tests que llaman a `analyze()` establecen
`gamePhase = 5` (o 6) y «primean» la transición con un primer frame en verde.
Ratio: `tests/TestGreenFlag.cpp` añadido con los casos de spec 39/40:
- Todas las fases no verdes → 0 incidentes.
- FCY/SC (6) → sigue detectando.
- Primer frame verde → nada emitido (grace).
- Impactos pre-verde → nunca retroactivos.

---

## 4. Separación de conceptos por detector

| Detector                     | Evento primario    | Notas |
|------------------------------|--------------------|-------|
| `ImpactDetector`             | IMPACT             | Basado solo en `mLastImpactMagnitude`/`mLastImpactET` reales del SDK; histéresis 0.25 s por piloto. |
| `SuddenStopDetector`         | ACCIDENT           | Única fuente de accidentes: caída brusca de velocidad de pico-pista con corroboración (impacto/damage/parado). Constantes en config. |
| `SurfaceDetector`            | (alimenta OFF_TRACK) | Debounce por TIEMPO (400 ms) — ver §5. |
| `OffTrackDetector`           | OFF_TRACK          | Cuenta ruedas fuera usando `switch` explícito sobre el enum del SDK — ver §6. |
| `SpinDetector`               | SPIN               | Solo giros ≥ semi-spin salen como SPEIN independiente; correcciones/oversteer quedan como modificador. |
| `DamageDetector`             | DAMAGE (modificador) | Solo estado del coche (`mDentSeverity`/`mDetached`) — nunca causa un ACCIDENT por sí mismo. |
| `StoppedDetector`            | STOPPED (modificador) | Parado puro: cuánto tiempo y dónde, sin clasificación. |
| `MechanicalDetector`         | MECHANICAL         | Solo síntomas (pieza desprendida / pérdida de rendimiento tras haber rodado en ritmo de carrera). Nunca es un crash. |
| `StoppedCarDetector`         | STOPPED            | Corroborador legacy; **emite `STOPPED`, ya NO `OFF_TRACK`** (spec: coche parado ≠ salirse de pista). |
| `WheelLockDetector`          | WHEEL_LOCK         | Ratio de rueda/coche + freno. |
| `ContactDetector`            | (correlación multicoche) | Impacto correlacionado en tiempo+espacio → involucra a ambos pilotos. |

El clasificador asigna **una** categoría primaria por piloto con prioridad estricta
`ACCIDENT > OFF_TRACK > MECHANICAL > SPIN`, aplica la ventana de impacto reciente
(bloquea MECHANICAL tras un crash 10 s) y el cooldown por episodio (6 s).

---

## 5. Debounce por tiempo en `SurfaceDetector`

El debounce pasó de contar **frames** a medir **tiempo continuo**:
`SurfaceDebounceMs` (400 ms). Una variación de superficie de un solo frame nunca
puede disparar un off-track, y un coche que hace kerbs+riesgos en barla no acumula
«frames». El `State` por piloto ahora guarda `offSince` (instante en que se salió)
en lugar de un contador.

---

## 6. Acceso seguro al enum `SurfaceType` en `OffTrackDetector`

El enum del SDK (`DRY=0, WET=1, GRASS=2, DIRT=3, GRAVEL=4, RUMBLE_STRIP=5,
SPECIAL=6, UNKNOWN=255`) **no es gapless respecto al array original**, y la
máscara anterior indexaba `counts[4]` por valor de enum, lo que mezclaba DIRT y
GRAVEL. Ahora se usa un `switch` explícito (spec §15) y la superficie dominante se
decide por contadores GRASS/DIRT/GRAVEL; RUMBLE_STRIP nunca cuenta como fuera.

---

## 7. Prioridad de replay (§31)

`IncidentScoreEngine::severityToPriority()` reescrito con los tiers de la spec
(antes, un ACCIDENT moderado quedaba por debajo de un SPIN, lo que invertía el
orden de reproducción):

| Escalera                | Prioridad |
|-------------------------|-----------|
| Multi-Car               | 100       |
| Critical accident       | 95        |
| Major / Severe accident | 90        |
| Accident (moderate)     | 80        |
| Spin                    | 70        |
| Major off-track/gravel  | 60        |
| Off-track               | 40        |
| Mechanical              | 30        |
| Minor / Wheel-lock      | 20        |
| Pit-stop                | 25        |

---

## 8. Limpieza de estado residual por sesión (`SHMReader`)

`accumulatedDamageByDriver_`, `maxImpactByDriver_` y `lastImpactETByDriver_`
sobrevivían entre sesiones. Ahora `SHMReader` guarda `prevET_` y, cuando
`mCurrentET` retrocede (nueva sesión/restart), limpia los tres acumuladores —
los daños de una sesión anterior no pueden latchear en la siguiente.

---

## 9. Configuración centralizada

Todo vive en `broadcast/IncidentConfig.h`: fases de verde, umbrales y tiempos de
impacto/superficie/giro/parado/mecánico/detención-brusca/bloqueo, pesos de puntuación,
débounce (frames y ms), constantes de agrupación (`GroupingTime`/`GroupingDistance`)
y escalera de ReplayPriority. Los detectores ya no declaran constantes propias.

---

## 10. Verificación

- **Tests** (`build\Release\LMUBroadcast_tests.exe`): **45 test cases, 183/183
  assertions OK**.
  - Actualizados: `tests/TestIncidentDetector.cpp`, `tests/TestIncidentDetectorV2.cpp`,
    `tests/TestIncidentClassifier.cpp` (gamePhase=5 + priming de grace frame).
  - Añadido: `tests/TestGreenFlag.cpp` (spec 39/40) y registrado en `CMakeLists.txt`.
- **Build principal** (`LMUBroadcast.sln`, Release): **0 errores** → `bin\Release\LMUBroadcast.exe`.

---

## 11. Cumplimiento por secciones de la spec (resumen)

| Secciones | Requisito                          | Estado |
|-----------|------------------------------------|--------|
| 2–6       | Máster de bandera verde            | Implementado (gamePhase 5/6; OFFs resto) |
| 3, 39     | 0 incidentes pre-green / grace frame | Implementado + test |
| 4         | Reset de estado en transición      | Implementado (`resetDetectionState` + grace) |
| 15        | SurfaceType sin indexado por enum  | Implementado (switch) |
| 17        | Debounce de superficie por tiempo  | Implementado (`SurfaceDebounceMs`) |
| 31        | Tiers de ReplayPriority            | Implementado |
| 39, 40    | Tests de bandera verde             | Implementados (`TestGreenFlag.cpp`) |
| 44        | Informe final                      | Este documento |

---

## 12. Pendientes / notas

- El feed de pruebas es determinista (matemáticas en memoria); queda pendiente
  validar en vivo con telemetría real de LMU (principalmente el umbral de 400 ms de
  superficie y las transiciones FCY/SC).
- `StoppedCarDetector` se conserva como corroborador legacy; si se confirma en
  carrera que `StoppedDetector` basta, puede retirarse del registro.