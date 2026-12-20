# Textures ASTC — détection matériel et décodage de repli CPU — 20 décembre 2026

## Écart corrigé

Les formats ASTC (4x4 à 12x12, Unorm et Srgb) étaient déjà définis dans
`gpu/texture/format.h` et mappés depuis les TIC (`interconnect/common/textures.cpp`),
mais deux maillons manquaient :

1. Aucune détection des capacités du GPU : `TraitManager` ne sondait que les formats
   BCn (`bcnSupport`). Sur un hôte sans ASTC matériel, `vkCreateImage` échouait
   brutalement à la première texture ASTC échantillonnée.
2. Aucun décodage de repli : `ConvertHostCompatibleFormat` ne gérait que BCn et
   `SynchronizeHostImpl` levait « Unsupported guest format » pour tout format hôte
   différent de l'invité autre que BCn.

## Changements

### Décodeur ASTC (nouveau)

- `app/src/main/cpp/skyline/gpu/texture/astc/` — sous-ensemble de décodage du
  décodeur de référence ARM astc-encoder, repris tel quel du roll
  `third_party/astc-encoder` de SwiftShader (Apache-2.0, copyright 2011-2020 Arm
  Limited, voir `LICENSE.txt` et `README.md` du dossier). Seuls les fichiers du
  chemin de décodage sont inclus (13 fichiers), l'encodeur et le CLI étant
  exclus. Même précédent que `bc_decoder.cpp` (décodeur BCn dérivé de SwiftShader).
- `app/src/main/cpp/skyline/gpu/texture/astc_decoder.{h,cpp}` — enveloppe Strato :
  itération des blocs, découpe des blocs de bord (`ceil` + écrêtage à l'écriture),
  conversion clampée vers R8G8B8A8, texels NaN écrits en magenta opaque (comportement
  du décodeur SwiftShader). Un descripteur de taille de bloc est mis en cache par
  taille (construction coûteuse, ~1 Mio chacun) sous mutex, la table de quantization
  n'est construite qu'une fois. Le décodage concurrent est sans état partagé après
  initialisation. Seuls les blocs LDR sont décodés (`DECODE_LDR`), la conversion sRGB
  étant laissée au format d'image hôte, comme pour BCn.

### Détection matériel

- `gpu/trait_manager.h` — `std::bitset<14> astcSupport`, ordonné 4x4, 5x4, 5x5, 6x5,
  6x6, 8x5, 8x6, 8x8, 10x5, 10x6, 10x8, 10x10, 12x10, 12x12 (certains GPU n'exposent
  qu'un sous-ensemble des tailles de bloc).
- `gpu/trait_manager.cpp` — chaque bit requiert le support Unorm **et** Srgb du format
  via `getFormatProperties`, même sonde que BCn. Ajout de « ASTC Support » au
  `Summary()`.

### Intégration TexMan (`gpu/texture/texture.cpp`)

- `ConvertHostCompatibleFormat` : chaque format ASTC non supporté est remplacé par
  `R8G8B8A8Unorm`/`Srgb`, exactement comme le chemin BCn existant.
- `SynchronizeHostImpl` : les 28 formats ASTC invités décodent via
  `astc::DecodeR8G8B8A8` par tranche et par niveau de mip, après dés swizzle.
- `SynchronizeGuest` : garde spécifique ASTC — sans encodeur CPU, une texture ASTC
  écrite par le GPU conserve ses octets invités (LOGW) au lieu de lever une
  exception qui tuait le thread invité. La mémoire invitée n'est jamais libérée tant
  que les formats diffèrent (`FreeGuest`), les écritures CPU restent donc valides.
  Ce chemin est défensif : Maxwell ne peut pas écrire dans des formats compressés,
  les textures ASTC sont échantillonnées.
- `IsAstcGuestFormat` : aide statique pour la garde ci-dessus.

### Build et tests

- `app/CMakeLists.txt` — les 13 sources vendues + `astc_decoder.cpp` ajoutées.
- `tools/astc_tests/` — tests fonctionnels indépendants du APK (`astc_decoder_test.cpp`,
  shim `common.h` minimal, `run.sh` avec ASan/UBSan sous g++). Couverture : bloc
  d'erreur (magenta), bloc valide minimal (mode 0x13, poids QUANT_8 4x2, extrémités
  LUMINANCE nulles → noir opaque), bloc void-extent invalide (magenta), les 14
  tailles de bloc avec dimensions non alignées (écrêtage des bords), déterminisme,
  arguments invalides (exceptions), décodage concurrent sur 8 threads.

## Vérifications effectuées

- Les 12 fichiers vendus compilent sans avertissement (clang++ C++20, vérification
  syntaxique puis liaison réelle).
- `astc_decoder.cpp` et le test compilent avec `-Wall -Wextra -Werror`.
- Suite complète des tests exécutée avec succès (hôte clang++, sans sanitiseurs —
  l'exécution Android de cet appareil n'a pas le runtime ASan ; `run.sh` les active
  sur un poste de bureau g++).
- Les 28 noms d'énumération `vk::Format::eAstc*` utilisés ont été recoupés avec
  `app/libraries/vkhpp/vulkan/vulkan_enums.hpp`.
- `ConvertHostCompatibleFormat`, `IsAstcGuestFormat` et l'appel de décodage ont été
  re-compilés hors projet via un hôte d'extraction (stubs Vulkan/Format), les
  dépendances complètes (boost, fmt, NDK) n'étant pas disponibles ici.
- Aucun build APK complet n'a été réalisé sur cet appareil (ni NDK ni gradle) ; la
  compilation Gradle/NDK reste à faire sur la machine de build.

## Limites

- Pas d'encodeur ASTC : la remise à jour invités d'une texture ASTC écrite par le GPU
  n'est pas possible (données invités conservées, avertissement journalisé). Sans
  effet en pratique car les jeux n'écrivent jamais dans de l'ASTC (Maxwell ne supporte
  pas l'écriture dans des formats compressés).
- LDR uniquement : les TIC Switch n'utilisent que de l'ASTC LDR ; l'extension
  `VK_EXT_texture_compression_astc_hdr` n'apporte rien aux formats TIC et n'a pas
  été ajoutée.
- Coût du repli : R8G8B8A8 pèse 4 fois un bloc ASTC 4x4 (8 bits/pixel) et le décodage
  CPU s'exécute à chaque synchronisation hôte. Concerne uniquement les GPU sans ASTC
  matériel (rare sur Adreno/Mali récents) ; les GPU avec support complet sont
  inchangés, la détection étant unique au démarrage.
- Les texels NaN (données corrompues) deviennent magenta au lieu de se comporter
  comme le matériel, qui les interprète différemment selon les pilotes.

## Test manuel

```bash
bash tools/astc_tests/run.sh          # g++ + ASan/UBSan (poste de bureau)
CXX=clang++ bash tools/astc_tests/run.sh   # clang++ sans sanitiseurs si le runtime ASan est absent
```
