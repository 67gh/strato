# Dragon Ball: Sparking! ZERO — correctif de spécialisation des texel buffers TIC (30 décembre 2026)

## 1. Contexte et cause racine

Le diagnostic du 25 décembre 2026 (`RAPPORT_DIAGNOSTIC_DBZ_20261225.md`,
session `1798186395354-19875-e004d1a5`, build v9) montrait un crash
reproductible de DBZ Sparking! ZERO (`010035F022078000`) à ~54,7 s :

```
ERROR | ... | GPFIFO | Sampled texel buffer 5740 shader/TIC numeric type mismatch (formatWord=0x58D49203)
```

avec `formatWord=0x58D49203` = `R16G16B16A16` / composantes `Uint`, et la même
signature déjà présente les 23 et 24 décembre (buffers 5740/5762). La pile
passait par `Textures::GetTexelBuffer` ← `Pipeline::SyncDescriptors` ←
`Maxwell3D::PrepareDraw`.

Cause : contrairement au chemin compute
(`kepler_compute::MakePipelineShader`), le chemin graphique
(`maxwell3d::MakePipelineShaders`) ne spécialisait jamais les types
numériques des texel buffers à partir des TIC liées avant
`CompileShader`. Les descripteurs conservaient leurs valeurs par défaut
(`TextureBufferDescriptor::numeric_type = Float`,
`ImageBufferDescriptor::numeric_type = UnsignedInt`) même quand la TIC
liée était `Uint` (type du crash DBZ). Le shader SPIR-V était donc émis
avec un type d'image incompatible avec la TIC, et `GetTexelBuffer`
rejetait le tirage. De plus, le cache d'étapes graphiques et le bundle
d'état de pipeline disque ne suivaient pas ce type, et la table
`PipelineManager::map` ne conservait qu'un pipeline par
`PackedPipelineState` : deux états identiques avec des TIC de types
numériques différents pouvaient réutiliser le mauvais pipeline compilé.

## 2. Correctif implémenté

Commit `33d5d175` « Specialize graphics texel buffer numeric types from
TIC » (rebasé sur le bump CI `5c509893`, versionCode 12) :

- **Spécialisation graphique** : `SpecialiseTexelBufferNumericTypes`
  dans `gpu/interconnect/maxwell_3d/pipeline_manager.cpp` lit le handle de
  descripteur (primaire/secondaire, `shift_left`/`secondary_shift_left`)
  puis renseigne `numeric_type` pour tous les
  `texture_buffer_descriptors` et pour les `image_buffer_descriptors` de
  format `Typeless`, avant `CompileShader`, via le callback enregistré.
- **Dépendance de cache d'étapes** :
  `ShaderCacheDependency::Type::TexelBufferNumericType` ajouté dans
  `gpu/shader_manager.h/.cpp` ; `DependencyRecorder` mémorise et enregistre
  chaque type TIC, `LookupGraphicsStage` rejoue/valide cette dépendance
  (comme les lectures de constant buffer et types de texture).
- **Accesseurs** : `PipelineStateAccessor::GetTexelBufferNumericType`
  implémenté par `RuntimeGraphicsPipelineStateAccessor` (lecture TIC +
  ajout au bundle) et `FilePipelineStateAccessor` (lookup bundle).
- **Persistance disque** : `PipelineStateBundle` gagne
  `TexelBufferNumericTypeEntry`, `texelBufferNumericTypeCount`,
  `AddTexelBufferNumericType`/`LookupTexelBufferNumericType` et la
  sérialisation/désérialisation correspondante ;
  `PipelineCacheFileHeader::Version` passe de 3 à 4 pour invalider les
  anciens caches.
- **Sélection multi-variantes** : `Pipeline::MatchesTexelTypes` compare,
  pour chaque étage actif, tous les éléments des texel buffers uniformes et
  stockage `Typeless` liés au type TIC courant. `PipelineManager::map`
  associe désormais `PackedPipelineState` à un
  `std::vector<std::unique_ptr<Pipeline>>` : `FindOrCreate` réutilise la
  variante compatible ou en crée une nouvelle (les anciennes restent
  valides pour les command buffers en vol), `LoadPipelines` charge toutes
  les variantes du cache, et `PipelineState::Flush` valide la cible du
  cache de transition avec `MatchesTexelTypes`.

## 3. Tests hôtes

Exécutés localement avec clang 21 (cible Android, `-fPIE -pie`,
ASan/UBSan) via les harnais `tools/render_tests/` :

- `tools/render_tests/graphics_texel_numeric.py` (nouveau) :
  **PASS** — spécialisation des handles primaires/secondaires et
  `shift_left`, seuls les descripteurs `Typeless` sont spécialisés,
  `MatchesTexelTypes` vérifie tous les éléments et ignore les compositions
  typées/étages inactifs.
- `tools/render_tests/pipeline_state_bundle_test.py` (nouveau) :
  **PASS** — aller-retour de sérialisation du bundle avec types numériques,
  types de texture, constant buffers, clés et binaires d'étages ;
  `Reset` efface les anciens types numériques.
- `tools/render_tests/texel.py` : **PASS** (ASan/UBSan, TIC et hazards).
- `tools/render_tests/run.py` (partie transitions buffers et sélection de
  variantes compute) : **PASS** ; l'échec restant local porte uniquement sur
  la casse du message d'assertion (`assertion` vs `Assertion`) avec la
  libc de l'environnement, pas sur le code testé.
- `tools/diagnostics_tests/run.py` et
  `tools/thread_trace_tests/run.py` (5 variantes) : **PASS** après le
  correctif v12.

## 4. Build CI et validation sur S21

### 4.1 Build CI

- Commits poussés sur `master` : `680f6326` (v12, réduction du coût de
  l'enregistreur de diagnostics) puis `33d5d175` (correctif DBZ).
- Les workflows du fork `67gh/strato` avaient été désactivés par GitHub
  (« scale of GitHub Actions usage ») ; le mainteneur les a réactivés le
  30/12 et le build a été relancé manuellement : run CI `52752553162` sur
  `33d5d175`, **SUCCESS** (terminé le 2026-12-30T13:06:51Z, job `build`
  `163272888636`), bump CI `5c509893` (versionCode 12) sur
  `origin/master`.
- Artefacts récupérés dans
  `/data/user/0/ai.antigem/files/usr/tmp/apk_v12/` :
  `apk_artifact/strato-mainline-release.apk` (28 539 708 octets, sha256
  `296fe5b98d8668dec3944c872ae644d1fe6ee6437e525106ba2feeb9587b7302`,
  `unzip -tq` OK) ; `release-commit-artifact` =
  `5c509893ca9e3edf97c6ca247f74314178e05cae`.

### 4.2 Installation et test DBZ v12 sur le S21

- APK v12 installé sur le S21 : `versionCode=12`, `versionName`
  `v2026.12.28-6891f59fb9a0-master-5c509893ca9e`.
- Préférences et réglages sauvegardés avant test dans
  `/data/user/0/ai.antigem/files/usr/tmp/s21_backup_20261230/`
  (`prefs.xml`, `settings.txt`).
- Lancement de DBZ Sparking! ZERO (`010035F022078000`) depuis
  `/sdcard/Aswitch/DRAGON BALL Sparking ZERO Switch XCI Base Game.xci`
  + dossier `/sdcard/Aswitch/DRAGON BALL Sparking! ZERO/`.
- Session `1798655870341-10380-16c4e908` (PID 10380), `log_level=3`
  (Warning) appliqué temporairement : l'écran **Notice** anglais est
  atteint (`A Next`, `X Change Language`), captures 1920×1080 dans
  `/data/user/0/ai.antigem/files/usr/tmp/s21_shots/` (`dbz_a1.png`,
  `dbz_a2.png`, `dbz_seq_1..3.png`, `dbz_launcher_20261230.png`).
  Mesures : ~30 FPS, RSS ~2,4 Go, 23–25 pipelines compilés, 17 222 draws
  à 44 s ; **aucun crash TIC observé** pendant la session. Le gameplay
  n'a pas pu être atteint (les appuis `uinput_pad key a` n'ont pas
  avancé l'écran Notice) et la validation au-delà de ~55 s / du crash
  v9 (~54,7 s) reste donc à confirmer.
- Les logs Npad des 23/12 (`remote_sessions/23_11_dbz` et
  `23_12_dbz`) montrent que DBZ supporte bien `Pro-Controller` et
  `Joy-Con Handheld/Dual` (`SetSupportedNpadStyleSet`), donc le style
  manette par défaut n'est pas en cause.

### 4.3 Régression signalée : manette de contrôle à l'écran

- Les captures v12 ne montrent **aucune manette à l'écran** (seuls les
  FPS `30 FPS • 2403 MB`, le bouton `Diagnostic` et les éléments du jeu
  sont visibles).
- Cause identifiée dans le code : `EmulationActivity.kt:509` masque
  l'overlay via
  `binding.onScreenControllerView.isInvisible = isControllerConnected()`
  et `isControllerConnected()` (ligne 776) renvoie `true` dès qu'un
  `InputDevice` Android expose `SOURCE_JOYSTICK`. Or le harnais de test
  laisse tourner sur le S21 la manette virtuelle `uinput`
  **« Strato Virtual Pad »** (PID 21280, axes/boutons joystick), donc
  Android la voit comme un contrôleur et l'overlay reste invisible. Ce
  n'est pas une régression du code v12 : aucun fichier
  input/onscreen n'a changé entre v11 et v12 (commits `680f6326`,
  `33d5d175` = diagnostics et graphique uniquement).
- Les boutons tactiles de l'overlay appellent directement
  `InputHandler.setButtonState(0, ...)` et ne dépendent pas de
  `eventMap` ; dès que l'overlay est visible (arrêt de `uinput_pad` ou
  clic sur le toggle œil), ils doivent refonctionner. À l'inverse, les
  événements `KeyEvent` du pad virtuel dépendent du mappage par
  descripteur (`input.bin`), ce qui explique que `key a` n'ait pas
  avancé Notice si le descripteur courant n'est pas mappé.
- Action corrective immédiate sur le S21 : arrêter `uinput_pad` (`quit`
  dans `/data/local/tmp/pad.cmd` ou arrêt du processus) puis rouvrir
  DBZ, ou toucher le toggle de la manette à l'écran.
- Vérification restante (S21 injoignable depuis le 31/12 01:32, voir
  ci-dessous) : confirmer la disparition de `Strato Virtual Pad` dans
  `dumpsys input`, l'affichage de la manette à l'écran, l'appui tactile
  sur `A`/`Next` jusqu'au gameplay, et l'absence du crash TIC au-delà de
  54,7 s.

### 4.4 Indisponibilité du S21

Le S21 n'est plus joignable en ADB depuis le 31/12 ~01:32 (coupure de
`192.168.1.110:45765`, timeouts puis ports suivants fermés). L'hôte
d'exécution n'a plus de Wi-Fi sur le réseau `192.168.1.0/24` (l'AP
partagé `9835855768-2G` a disparu des scans à partir du 31/12 ~09:26
UTC) et le scan ZeroTier `10.147.17.0/24` ne trouve aucun pair. Les
tests réels reprendront dès que le S21 sera reconnecté au même réseau
(port ADB à redécouvrir par scan 30000–60000).

## 5. Sécurité et restauration en fin de tests

- Le jeton GitHub utilisé pour les builds/artefacts reste exposé dans
  l'historique et `opencode.db` : **à révoquer par l'utilisateur**.
- Restauration S21 à effectuer à la reprise : remettre
  `prefs.xml` sauvegardé (`log_level=5`, notamment car `log_level=3` a
  été appliqué pour le test DBZ), restaurer les réglages système
  (`accelerometer_rotation=1`, `user_rotation=0`,
  `stay_on_while_plugged_in=15`), réactiver les paquets encore
  désactivés de `s21_disabled_pkgs.txt` sans toucher aux 15 paquets
  désactivés par l'utilisateur, et **arrêter `uinput_pad`**.
