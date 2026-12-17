# Carnifice

## Compilar no Windows
1. Instale o Visual Studio 2022 Community (opção "Desenvolvimento para desktop com C++"), o CMake e o Git.
2. Abra o terminal nesta pasta e rode:
   cmake -B build
   cmake --build build --config Release
3. Copie a pasta Carnifice.vst3 de build/Carnifice_artefacts/Release/VST3 para C:\Program Files\Common Files\VST3
4. Na DAW, procure por plugins novos.

## Compilar pelo GitHub (sem instalar nada)
Envie todo o conteúdo para um repositório (incluindo a pasta .github), abra a aba Actions e baixe o arquivo gerado.

## Uso
Guitarra na entrada 1. Comece com o volume do monitor baixo.
GATE: suba até o chiado sumir nas pausas. PITCH: em semitons (-2 = um tom abaixo).
