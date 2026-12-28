# STUTTR — Master Chop & Glitch Engine
VST3 (Windows/macOS) y AU (macOS). JUCE 8.0.12 se descarga solo con `FetchContent`.

## Estructura
    CMakeLists.txt
    .gitignore
    .github/workflows/build.yml
    src/Engine.h     (DSP)
    src/Plugin.cpp   (parámetros, host e interfaz)

## Uso
- STUTTER: mantener (momentary) o alternar (LATCH).
- En CHOP solo corta; REPEAT actúa en BUFFER y GLITCH (0 = corte puro, 100 = solo repetición).
- GLITCH: pasos pares en reversa y pasos 13-16 al doble de velocidad.

## Arquitectura DSP
- Estado: buffer circular estéreo de 10 s reservado en `prepareToPlay`, punto de congelado, rampas `gate` y `act`.
- Tiempo: paso = floor(ppq / división) mod 16; muestras del loop = sr * 60 / bpm * división.
  Con el transporte detenido usa un reloj interno.
- Al disparar se congela el audio anterior y se deja de grabar hasta soltar.
- Sin latencia reportada ni lookahead.

## Clicks y fase en el master
1. Gate y disparo usan rampas con curva suave (mínimo 1 ms, máximo 50 ms).
2. Cada vuelta del loop tiene fade de entrada y salida.
3. Apagado, la salida es idéntica a la entrada.
4. Low/High Cut solo afectan la señal wet y se omiten en sus extremos. Con MIX parcial y filtros
   activos puede haber cancelaciones por fase: para cortes limpios usa MIX 100.
5. Cambiar de división o modo mientras suena puede producir un salto audible.

## Compilar
GitHub: pestaña Actions, descargar STUTTR-Windows o STUTTR-macOS.
Local: `git clone <tu repo> && cd <tu repo> && cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`

## Probar en REAPER
Windows: `STUTTR.vst3` a `C:\Program Files\Common Files\VST3\`.
macOS: a `~/Library/Audio/Plug-Ins/VST3/` (AU en `Components/`). Al no estar firmado:
`xattr -cr <plugin>` y `codesign --force --deep -s - <plugin>`; si no carga, `chmod +x <plugin>/Contents/MacOS/STUTTR`.
Re-scan y ponlo al final de la cadena FX del Master.

## Presets
Pre-Drop Cut (1/4, pasos alternos), 1/16 Build (buffer), Reverse Cut (glitch 1/8).

JUCE tiene licencia AGPLv3/comercial.
