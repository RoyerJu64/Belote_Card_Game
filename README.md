# Belote / Coinche en ligne

Jeu de cartes multijoueur en **C++20** : client **3D Raylib**, serveur **TCP Asio**
faisant autorité. Un seul moteur, partagé entre les jeux, conçu pour aller de la
**Belote** à la **Coinche** (et plus tard au **Tarot**) **sans duplication**.

> État : Belote et Coinche jouables de bout en bout (enchères + jeu de la carte +
> scoring), en réseau, avec des bots pour compléter la table.

---

## Sommaire
- [Fonctionnalités](#fonctionnalités)
- [Architecture](#architecture)
- [Compilation](#compilation)
- [Lancer une partie](#lancer-une-partie)
- [Jouer avec des amis](#jouer-avec-des-amis)
- [Modifier les graphismes](#modifier-les-graphismes)
- [Tests](#tests)
- [Organisation du dépôt](#organisation-du-dépôt)
- [Limites connues & pistes](#limites-connues--pistes)

---

## Fonctionnalités

- **Deux modes au choix au lancement** (sélecteur dans le salon) :
  - **Belote** — enchère « à la retourne » (5 cartes + retourne, deux tours
    prendre/passer, redistribution si tout le monde passe) ; score avec **chute**
    (l'équipe preneuse doit battre la défense, sinon 0 / 162).
  - **Coinche** — enchère **chiffrée** (80 → 160, **capot**), avec **contre (×2)**
    et **surcontre (×4)** ; contrat réalisé ou *chute*.
- **Client/serveur faisant autorité** : le serveur valide chaque coup, le client
  n'affiche que ce que le serveur lui envoie (et recalcule les coups légaux côté
  client uniquement pour le confort visuel).
- **Jusqu'à 4 joueurs humains** ; les sièges vides sont tenus par des **bots**. Si
  un joueur se déconnecte en cours de partie, un bot reprend son siège.
- **Table en 3D** dans une brasserie parisienne modélisée avec **Blender** : éclairage
  précalculé, ombres douces, reflets sur le vernis, dorures métallisées, cartes
  dessinées pour le jeu, distribution et plis animés.
- **Léger** : 3 à 9 ms par image en 1080p sur un Intel Iris Xe intégré, selon sa
  fréquence du moment ; un rendu « Léger » est proposé au menu (`--light` coupe en
  plus l'anticrénelage : environ deux fois moins de travail).
- **Mode démo auto-piloté** (`--auto`) pour voir une partie se jouer seule.

## Architecture

Le cœur du projet est l'idée qu'une carte ne porte **que son identité** (couleur +
rang) : ses points et sa force dans un pli sont **calculés par les règles**, jamais
stockés. Tout le reste (deck, plis, joueurs, équipes, réseau) est partagé tel quel.

Ajouter un jeu = fournir **un triplet** injecté dans le moteur générique :

| Axe              | Belote                       | Coinche                          |
|------------------|------------------------------|----------------------------------|
| Jeu de la carte  | `BeloteRules`                | `BeloteRules` *(identique)*      |
| Enchère          | `BeloteBidding` (retourne)   | `CoincheBidding` (chiffrée)      |
| Scoring          | `scoreBeloteContract` (chute)| `scoreCoincheContract` (contrat) |
| Donne initiale   | 5 + retourne                 | 8, sans retourne                 |

Points clés :

- **`IGameRules`** (`common/.../engine/IGameRules.hpp`) — règles du jeu de la
  carte (deck, légalité « fournir / couper / monter », force, points, vainqueur du pli).
- **`IBiddingRules`** (`common/.../engine/IBiddingRules.hpp`) — l'enchère ; les
  règles possèdent **toutes** les transitions (à qui le tour, changements de tour,
  clôture). Types associés dans `engine/Bidding.hpp` (`Contract`, `BidAction`,
  `AuctionState`).
- **`GameTable`** — le cœur événementiel faisant autorité, avancé coup par coup
  (`startRound` → phase `Bidding` → `applyBid` → phase `Playing` → `applyMove`).
  Scoreur et règles d'enchère sont **injectés** ; `games/GameMode.hpp` assemble le
  bon `GameTable` selon le mode via `makeTable(GameMode, target)`.
- **`protocol/`** — encodage binaire big-endian, borné, avec *framing*
  `[u32 len][u16 type][payload]` ; messages `Login`, `StartGame{mode}`, `PlayCard`,
  `Bid{kind,suit,value}`, `GameState`, `RoundResult`, `MatchResult`, etc.
- **`server/`** — un seul `io_context` (donc aucun verrou) ; `GameServer` détient
  une table, place les humains, complète avec des bots, fait enchérir/jouer les bots.
- **`client/`** — boucle de rendu mono-thread qui pompe Asio sans bloquer. Trois couches :
  - `TableView`, le « metteur en scène » : met les paquets du serveur en file et les
    applique un par un au rythme des animations (les bots répondent en rafale) ;
  - `gfx/Renderer` : la salle, les cartes, les ombres et les reflets ;
  - les scènes `MainMenu` → `Lobby` → `Game`, qui ne dessinent que l'interface.

## Compilation

### Dépendances
- **CMake ≥ 3.20** et un compilateur **C++20** (GCC 11+, Clang 14+, MSVC 2022).
- Asio et Raylib sont récupérés automatiquement via **FetchContent** (rien à
  installer à la main).
- Le **client** (Raylib) nécessite, sous Linux, les en-têtes X11/OpenGL :
  ```bash
  sudo apt install libxinerama-dev libxcursor-dev libxi-dev \
                   libxrandr-dev libgl1-mesa-dev
  ```

### Construire

```bash
# Configurer (serveur + client activés ; ils sont OFF par défaut)
cmake -S . -B build -DCARDGAMES_BUILD_SERVER=ON -DCARDGAMES_BUILD_CLIENT=ON

# Compiler
cmake --build build
```

Options CMake :

| Option                   | Défaut | Rôle                                  |
|--------------------------|:------:|---------------------------------------|
| `CARDGAMES_BUILD_TESTS`  | `ON`   | tests unitaires / simulation          |
| `CARDGAMES_BUILD_SERVER` | `OFF`  | construit `belote_server`             |
| `CARDGAMES_BUILD_CLIENT` | `OFF`  | construit `belote_client` (Raylib)    |

> `common/` et `protocol/` sont du **C++ pur sans dépendance** et se compilent
> toujours — pratique pour les tests.

## Lancer une partie

**1. Démarrer le serveur** (port et objectif de points optionnels) :
```bash
./build/server/belote_server          # défaut : port 5555, objectif 1000
./build/server/belote_server 5555 500 # port 5555, partie à 500 points
```

**2. Lancer un client par joueur** :
```bash
./build/client/belote_client
```
Au menu, saisis un pseudo et l'adresse du serveur (défaut `127.0.0.1:5555`), puis
**Se connecter**. Dans le salon, choisis **Belote** ou **Coinche** et clique
**Démarrer** quand tout le monde est assis (les sièges libres deviennent des bots).

### Démo auto-pilotée
```bash
./build/client/belote_client --auto            # partie Belote jouée toute seule
./build/client/belote_client --auto --coinche  # idem en Coinche
```

## Jouer avec des amis

Une personne héberge le **serveur**, tout le monde lance le **client** vers son adresse.

- **Même réseau local** : l'hôte lance le serveur, récupère son IP locale
  (`ip a` → ex. `192.168.1.42`), les amis mettent cette IP + le port dans le menu.
- **Par Internet** : le plus simple est un **VPN overlay** (Tailscale, ZeroTier) —
  chacun obtient une IP privée stable, on se connecte comme en LAN, sans ouvrir de
  port. Alternatives : redirection du port `5555/TCP` sur la box (IP publique de
  l'hôte), ou héberger le serveur sur un petit **VPS**.

### Pour les joueurs Windows (aucune compilation)

Les amis sous Windows **n'ont rien à compiler** : ils récupèrent un `.exe` prêt à
l'emploi. Les binaires Windows sont construits automatiquement par GitHub Actions,
avec le **runtime MSVC lié en statique** — le `.exe` est **autonome**, aucune DLL ni
« Visual C++ Redistributable » à installer.

**L'hôte (toi) prépare la diffusion, une fois :**

1. Pousse un tag de version pour publier une *Release* GitHub avec les `.exe` :
   ```bash
   git tag v1.0 && git push origin v1.0
   ```
   La Release apparaît dans l'onglet **Releases** du dépôt, avec `belote_client.exe`
   téléchargeable par un simple lien.
2. Installe **Tailscale** sur la machine serveur (`tailscale up`) et récupère son
   adresse : `tailscale ip -4` → une IP en `100.x.y.z`.
3. Lance le serveur : `./build/server/belote_server` (il écoute déjà sur toutes les
   interfaces, donc joignable via Tailscale sans configuration).

**Chaque ami, sous Windows :**

1. Installe **Tailscale** et rejoint ton *tailnet* (tu l'invites depuis la console
   d'admin Tailscale).
2. Télécharge `belote_client.exe` depuis la *Release* GitHub.
3. Double-clique le `.exe`, saisit un pseudo, met ton IP Tailscale `100.x.y.z` comme
   **hôte** et `5555` comme **port**, puis **Se connecter**.

> Tailscale traverse le NAT et les pare-feu tout seul : pas de redirection de port,
> pas d'IP publique. Astuce : avec **MagicDNS** activé, l'hôte est joignable par un
> nom stable (ex. `mon-pc`) au lieu de l'IP.

### Options du client

| Option                    | Effet                                                    |
|---------------------------|----------------------------------------------------------|
| `--server hôte:port`      | préremplit l'adresse du serveur                          |
| `--light`                 | rendu allégé, sans anticrénelage                         |
| `--size 1920x1080`        | taille de la fenêtre (F11 : plein écran)                 |
| `--auto` `[--coinche]`    | partie auto-pilotée                                      |
| `--script "…"` `--speed N`| fenêtre cachée pilotée par script, captures d'écran (voir `DevScript.hpp`) |

## Modifier les graphismes

Les sources sont dans `client/art/`, les fichiers produits dans `client/assets/`. Ces
derniers sont versionnés et **intégrés à l'exécutable** : ni Blender ni Chromium ne sont
nécessaires pour compiler ou jouer.

- `cards.py` — les 32 cartes et le dos, en SVG, avec un masque de dorure séparé ;
- `scene.py` — la salle, la table et les accessoires ; Blender y cuit l'éclairage ;
- `salon.blend` — la même scène, à ouvrir dans Blender pour l'explorer (elle est
  réécrite par `scene.py` : une retouche durable se fait dans le script).

```bash
client/art/build_assets.sh cards   # cartes seules (quelques secondes)
client/art/build_assets.sh scene   # salle et éclairage (~1 min sur GPU)
```

## Tests

```bash
ctest --test-dir build --output-on-failure
```

| Test             | Couvre                                                          |
|------------------|----------------------------------------------------------------|
| `common_smoke`   | briques de base (cartes, deck…)                                |
| `belote_sim`     | 5000 donnes aléatoires : légalité + conservation des points    |
| `gametable_test` | une partie complète pilotée comme le serveur                   |
| `bidding_test`   | enchère Belote « à la retourne » (tours, prise, donne nulle)   |
| `coinche_test`   | enchère chiffrée (paliers, contre/surcontre) + match complet   |
| `protocol_test`  | sérialisation / *framing* des messages                         |

## Organisation du dépôt

```
common/      moteur générique + jeux (C++ pur, sans dépendance)
  cards/       Card, Deck, Suit
  engine/      GameTable, IGameRules, IBiddingRules, Bidding, Trick, Player…
  games/belote/   BeloteRules, BeloteBidding, BeloteScoring, BeloteTable
  games/coinche/  CoincheBidding, CoincheScoring, CoincheTable
  games/GameMode.hpp   sélection du mode (makeTable / botBid)
protocol/    encodage binaire + messages réseau
server/      GameServer (Asio) + belote_server ; tools/ (client headless)
client/      belote_client (Raylib) : mise en scène, rendu 3D, interface, réseau
  art/         sources graphiques (Blender, SVG)
  assets/      modèles, textures, shaders et polices intégrés à l'exécutable
```

## Limites connues & pistes

- **Une seule table**, pas de salons multiples ni de code d'invitation.
- **Pas de reconnexion** : un siège quitté est repris par un bot (pas de reprise).
- Pas de comptes, pas de chiffrement applicatif, pseudos **ASCII** uniquement.
- Le **barème Coinche** est une variante volontairement simplifiée (ajustable).
- Builds **Windows** packagés via CI (Release sur tag `v*`) ; **macOS** non packagé.

Pistes naturelles : barème Coinche complet (annonces), salons + codes d'invitation,
reconnexion, builds multi-plateformes, et à terme le **Tarot** (le moteur est prêt
pour : `Suit::Trump`/`None` existent déjà).
