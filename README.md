# Batman Arkham Knight · Acessibilidade

Mod experimental para PC. Use a sua cópia do jogo e mantenha bancos de legendas, texturas, capturas, pacotes e binários fora do Git. Os testes de campanha foram feitos no Linux com Proton. A cobertura é parcial.

## Preparação

Este projeto ocupa `games/HelenBatmanKnight` no HelenHook. Para obter os projetos nas versões compatíveis, clone o HelenHook com `git clone --recurse-submodules`. Em um clone existente, use `git submodule update --init --recursive`. O alvo Win32 depende dos adaptadores de Asylum, City e Origins. Knight usa um auxiliar x64 e Direct3D 11.

Gere os bancos localmente com o importador C# em `tools/HelenCaptions` do HelenHook. Os caminhos dos exemplos são ilustrativos. Execute os comandos a partir da raiz do HelenHook e use uma pasta isolada para os testes. Não copie arquivos para a pasta da Steam.

## Arkham Knight · gameplay and movie captions

## Shared panel during gameplay

Use the English Steam 13250859 game in a 1280 × 720 or 1920 × 1080 window with **Audio Options → Subtitles → On**. Use the same Proton prefix, foreground client and compositor as for movies. The external helper samples the game window without changing the installed files. Build the movie index below and generate a private HUD index from the same local catalog. Use a new output file.

~~~powershell
dotnet C:\dev\helenhook\tools\HelenCaptions\importers\Arkham\bin\Release\net10.0\Arkham.dll --knight-hud "E:\steam\steamapps\common\Batman Arkham Knight\BmGame" C:\dev\helenhook\tools\HelenCaptions\output\knight-channels.db C:\dev\helenhook\tools\HelenCaptions\output\knight-gameplay.hkh
Set-Location C:\dev\helenhook\tools\GameAccessibility
node dist/cli.js resolve examples/games/knight.json examples/profiles/legendas.json --context examples/contexts/knight-gameplay.json
~~~

The following example uses Portuguese, size 2, opaque background, names and colors. Use 2 for the first numeric argument for English. The opaque background covers the native text in the tested layout. Lower opacity can let native text show through. Start the helper alongside the isolated game.

~~~text
KnightPreview.exe knight-channels.db 1 2 4 1 1 --gameplay "C:\Knight\Binaries\Win64\BatmanAK.exe" full.hkm knight-gameplay.hkh
~~~

The C# command checks the original English font and name table, renders masks using the embedded glyph outlines and binds the index to the SHA-256 of the database. All occurrences of an English string must have the same imported PT-BR translation. One representative event retrieves that text. It cannot establish event identity. The local index contains 105 eligible names and 16,899 eligible strings spanning 68,139 entries. These are candidates only.

Movie timing takes priority. Otherwise the matcher compares the name and body separately. At 720p it reads two 16-pixel rows at y=624 and 645. At 1080p it takes two 24-pixel rows at y=936 and 967 and area-averages each to 1280 × 16. Both layouts use the original HKH1 index. Other client sizes disable HUD recognition. For a wrapped cue, both halves must match the same catalog mask split at a gap in both subpixel phases. The matcher checks the centered continuation independently. Missing or unrelated continuations cannot complete the cue. The speaker and body must pass a similarity threshold, beat competing matches and repeat on a second sample. Uncertain results clear the panel. Only the visible English prefix provides the name. The palette is a presentation choice. Matching may miss lines or select a visually similar string. No text is transcribed from sound.

In the Proton diner test the panel displayed seven lines from the initial conversation (CityX_10_Ch1a.upk exports 865, 868, 871, 876, 879, 884, 887), including the wrapped line 879. The panel then displayed the wrapped civilian line (203), the response from Owens (333) and two civilian prompts after movement became available (13583, 13588). The 1080p test also showed Owens confronting the smoker (15853), bringing the combined diner total to twelve distinct lines. One repeated civilian hint briefly cleared while walking. In the next scene the panel recognized Penguin (CityZ transition, 5896). While gliding over Gotham the panel also showed a Thug line from the ambient dialogue bank. The translation is shared across multiple entries, so the exact package is unknown. Narration without a visible name stayed native. Two short lines with conflicting translations remained in English. Very short continuations, three-line cues and lines wider than the original catalog limit of 770 pixels remain outside this test. Other layouts and campaign scenes are unverified.

For regression testing, compile HudMatcherTests.cpp, HudMatcher.cpp and HelenRuntime/CaptionCatalog.cpp in an x64 developer shell using C++20, the repository include directory and winsqlite3.lib. Pass the database, HUD index and private double.rgb recording as positional arguments. The 91 RGB24 crops each measure 1280 × 37. Both locales must match the respective catalog text on 30 crops and abstain on 61. Seven crops also exercise removed and substituted continuations. Append diner1080.rgb to test 173 private RGB24 strips at 1920 × 55, with 79 accepted and 94 rejected in each locale. These are frames 55 through 227 inclusive of the second recording, cropped from y=936. Keep extracted assets and recordings out of version control.

## Movie playback on Proton

The external HelenHook helper follows the foreground window of the specified Steam 13250859 executable. It samples the upper eleven rows of a 32 by 18 luminance grid in the game client. The local index represents decoded frames at 30000/1001 fps. Two consecutive matching frames in the same video are required. A blank, ambiguous or unmatched image clears playback. Losing focus also hides the panel. A matching paused frame keeps the current position. The clock uses the matched frame number and the catalog's inclusive start and exclusive end times. It never infers words or identities.

The C# importer supplies the text, original packet digests and times. Generate the private index from a local installation with Python 3 and FFmpeg. It checks the movie sizes and hashes of their subtitle packets, decodes only the MPEG video, and verifies the frame count. Keep the index and database private. Use a new output path.

~~~powershell
Set-Location C:\dev\helenhook
$db = 'C:\dev\helenhook\tools\HelenCaptions\output\knight-channels.db'
python -B games\HelenBatmanKnight\index_movies.py 'E:\steam\steamapps\common\Batman Arkham Knight\BmGame\Movies' $db C:\dev\helenhook\output\knight-movies.hkm
Set-Location C:\dev\helenhook\tools\GameAccessibility
node dist/cli.js resolve examples/games/knight.json examples/profiles/filmes-pt.json --context examples/contexts/knight-movies.json
~~~

Use the x64 build described below with the game windowed at 1280 × 720, an SDR compositor and the same Proton prefix for both programs. Select the caption language, size and background from the movie profile. Leave names and colors at zero because the timed catalog has no separate speaker labels. The helper prepares the 42 localized panels when the window size becomes known. The verified test uses an opaque background. Native HUD subtitles can be enabled in Audio Options for gameplay. Their text may also be visible beneath the overlay on other layouts.

~~~text
KnightPreview.exe knight-channels.db 1 2 4 0 0 --movies "C:\Knight\Binaries\Win64\BatmanAK.exe" full.hkm
KnightPreview.exe knight-channels.db 2 3 4 0 0 --movies "C:\Knight\Binaries\Win64\BatmanAK.exe" full.hkm
~~~

The Proton opening test showed all three Portuguese cues of Intro_Part_2, including a run with native captions disabled. At 1080p the log recorded all eight Intro cue intervals between the diner and Gotham. Recognition dropped and resumed during the second and third intervals. CH10_Press_Gathers and Ending remain unverified. The movies-only profile excludes speaker controls. In combined mode the movie panel sits lower to cover the original subtitles.

Run python -B games\HelenBatmanKnight\test_index_movies.py for synthetic packet tests. From a Visual Studio x64 developer shell, compile MovieClockTests.cpp and MovieClock.cpp together as C++20 with C:\dev\helenhook\include on the include path. Pass one unused file path in a reserved scratch directory to the test executable. It checks acquisition, timing boundaries, focus, ambiguity and damaged input.

## Fixed preview

The x64 preview mode reads the first line of dialogue:Ace.upk#2498 and labels the sample. The standalone SDR swap chain tests Direct3D 11. The PNG test runs without the game. An optional external window can display the same fixed sample above the isolated game.

## Build and resolve

The current preview suppresses the sample's legacy speaker label because the asset identifies a voice type only. Use the native-only database from the C# importer's `--accessible` mode at `C:\dev\helenhook\tools\HelenCaptions\output\knight-channels.db`. The preview still uses the same event, original text, language and presentation settings. Historical screenshots with a speaker credit predate this change.

From a Visual Studio 2022 developer PowerShell with v143 and the Windows SDK, choose the Proton build when testing the Windows executable on Linux. Install the CLI dependencies as described in [GameAccessibility](../../tools/GameAccessibility/README.md).

```powershell
Set-Location C:\dev\helenhook
msbuild games\HelenBatmanKnight\HelenKnightPreview.vcxproj /p:Platform=x64 /p:Configuration=Release /p:HelenProtonWorker=true
Set-Location C:\dev\helenhook\tools\GameAccessibility
npm.cmd run build
dotnet build adapters/HelenHook/HelenHook.csproj -c Release
$bridge = 'adapters/HelenHook/bin/Release/net10.0/HelenHook.dll'
$manifest = 'examples/games/knight-preview.json'
$context = 'examples/contexts/knight-preview.json'
$profile = 'examples/profiles/legendas.json'
$plan = 'examples/runtime/knight-preview.json'
node dist/cli.js verify $manifest $profile $plan --context $context
if ($LASTEXITCODE) { throw 'Profile and plan do not match' }
$options = dotnet $bridge knight-preview $plan | ConvertFrom-Json
if ($LASTEXITCODE) { throw 'Invalid Knight settings' }
$options
```

For English use `examples/profiles/preview-en.json` with `examples/runtime/knight-preview-en.json`. For a new profile run `node dist/cli.js resolve $manifest $profile --context $context --out $plan` with a new path before verification. The campaign manifest remains independent.

## Prepare local data

After building both tools, stage a profile into a fresh folder outside Steam. The command checks the executable digest, the database identity, the sample event and its start time, all requested preferences and the bridge output. It prints the numeric choices in executable order and writes the plan, runtime settings and a local copy of the database. Keep the database private.

```powershell
Set-Location C:\dev\helenhook
python -B games\HelenBatmanKnight\stage_preview.py 'E:\steam\steamapps\common\Batman Arkham Knight\Binaries\Win64\BatmanAK.exe' C:\dev\helenhook\tools\HelenCaptions\output\knight-channels.db tools\GameAccessibility\examples\profiles\legendas.json C:\dev\helenhook\output\knight-13250859\preview-pt
```

## Run under Proton

Use the existing isolated test prefix. Supply the executable from `C:\dev\helenhook\bin\x64\Release\KnightPreview.exe` and a local Knight database. Pass the values returned by the bridge in this order.

```text
KnightPreview.exe DB LANGUAGE SIZE BACKGROUND NAMES COLORS OUTPUT.png
KnightPreview.exe knight-channels.db 1 2 3 1 1 dx11-pt.png
KnightPreview.exe knight-channels.db 2 3 4 1 0 dx11-en.png
```

Language 1 selects Brazilian Portuguese and 2 selects English. Sizes use indices 0 through 5. Background opacity runs from 0 to 4 in 25% steps. Names and colors use 0 or 1. A successful run verifies pixel blending, bounds, host render state, clearing and buffer resizing before writing the captured 1280×720 frame. A failure returns a nonzero exit code.
## External window

Use a composited desktop and windowed game in the same Wine prefix. Start the game and the helper in that prefix. Point the helper at the full Windows path to the isolated executable. Pass the five staged numbers from the chosen profile. An example in the test prefix follows.

```text
KnightPreview.exe captions.db 1 2 3 1 1 --follow "C:\Knight\Binaries\Win64\BatmanAK.exe"
```

The helper waits up to two minutes for a matching foreground window at least 640 × 360. It compares the owning process image path, ignores other applications, hides on focus loss and exits when the bound window closes. Its layered window has no input focus or mouse handling. It renders to its own D3D11 surface, verifies premultiplied alpha, caches pixels while the client dimensions stay constant and anchors the panel above the bottom twelfth of the viewport. Exclusive fullscreen is outside this test. The fixed line stays labeled as a preview independently of the speaker setting.

On Linux, mount the Steam source directory read-only in the Steam Linux Runtime environment and verify permissions before starting the isolated copy. Keep writable copies of the binaries and configuration. In the test setup, Xvfb needs a separate compositor for the transparent panel. The helper needs the same display, prefix and foreground window as the game.

Run `python -B games/HelenBatmanKnight/test_stage_preview.py` from the checkout after building the CLI. The tests cover both languages, an incompatible profile, incorrect catalog identity, missing translations and ambiguous credits.

## Proton evidence

The updated C# importer preserves the type of a thought when every linked AkDialogueLineSingle supplies an AkDialogueType of Thought or Thought_Low. The sample at Ace.upk#2498 has Thought_Low. Both D3D11 preview tests passed on Proton. The Portuguese title-screen capture shows the localized marker at 1235 × 695. This remains a fixed preview. The older evidence below uses the earlier catalog.

Steam 13250859 matched SHA-256 `2684b84dec2c31e5a00bff070b00ae41d4fed4fc4bade51e0d5bc64bfe1b83db` before and after the test. The isolated executable and original matched. The external preview followed a 1235 × 695 client inside a 1280 × 720 virtual display. PT-BR produced a 988 × 52 panel at (126, 608), English a 988 × 94 panel at (126, 566). We captured the real title screen with each profile and with the panel closed. No save was selected.

The Proton launch reported an unavailable optional NVIDIA updater. Starting a second helper via runinprefix reported Fontconfig configuration errors for two rejectfont glob rules. Both labels and the accents rendered in the recorded frames. Font discovery on other systems is unverified. The helper exits on a synchronous Wine window close as well as on game exit. No dialogue events were consumed. The sample can overlap startup credits, so it belongs only in preview mode.
