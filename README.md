# Taaque HUD pour RaceRoom

## Télécharger

[Télécharger TaaqueHUD.exe pour Windows x64](https://github.com/MatBlanchard/TaaqueHUD/releases/latest)

HUD Windows x64 écrit en C++17 avec Win32. Il lit la mémoire partagée `$R3E` de RaceRoom (API 3.6).

## Lancement

À partir de la version 1.1.0, le HUD vérifie automatiquement les nouvelles releases GitHub au démarrage. Lorsqu’une version plus récente est disponible, il télécharge l’exécutable, contrôle son empreinte SHA-256 et redémarre après l’installation. Sans connexion ou si le fichier ne peut pas être vérifié, la version installée démarre normalement.

Pour publier une mise à jour, incrémentez `currentVersion` dans `updater.hpp`, compilez, puis incluez `downloads/TaaqueHUD.exe` et son empreinte SHA-256 minuscule dans `downloads/TaaqueHUD.sha256` dans le commit marqué par le tag de release `vMAJEUR.MINEUR.CORRECTIF`.

Double-cliquez sur `TaaqueHUD.exe`. L’exécutable fonctionne sans Python. Lancez RaceRoom en mode fenêtré sans bordure pour afficher les widgets par-dessus le jeu.

Les widgets apparaissent en piste quand RaceRoom est visible et devant les autres fenêtres sur son écran. Ils restent affichés si une autre application est active et que le jeu reste dégagé. Ils se masquent si le Bureau Windows est actif, si le jeu est recouvert ou minimisé, dans les menus, au garage, en pause ou pendant un replay.
Une seule instance du HUD peut tourner dans la session Windows.

Dans le menu de l’icône près de l’horloge, **Profils → Nouveau profil** copie les réglages actuels dans un profil indépendant et l’active. Le même menu permet de revenir au profil par défaut ou de choisir un profil numéroté. Le HUD restaure le dernier profil utilisé au lancement.

Pour essayer les widgets avec des chronos simulés, depuis le dossier du projet :

```powershell
.\TaaqueHUD.exe --demo
```

## Compilation

Avec les outils C++ x64 de Visual Studio (MSVC) et le SDK Windows, exécutez :

```powershell
.\build.cmd
```

## Disposition

- **Ctrl + Maj + Alt + L** déverrouille ou verrouille les widgets. Un message temporaire au centre de l’écran confirme le changement en piste et en démonstration.
- **Personnaliser le HUD**, à gauche de l’écran quand les widgets sont déverrouillés, ouvre une fenêtre centrée. Choisissez le widget à régler dans la colonne de gauche.
- **Réglages par défaut** rétablit la position, les dimensions et les options du widget sélectionné après confirmation.
- Dans **Barre delta**, réglez la largeur et la hauteur séparément, choisissez les éléments affichés et personnalisez les couleurs de l’avance, du retard, des secteurs améliorés, des records, du texte et du repère de la barre. Sélectionnez une couleur puis ajustez ses trois curseurs RVB. Le panneau affiche un aperçu des réglages.
- Dans **Barre delta → Polices**, choisissez séparément la police et la taille de la valeur du delta, des secteurs, du temps estimé et du dernier tour. Le widget s’ajuste à la hauteur du contenu.
- Activez **Secteurs chronométrés seulement** pour masquer chaque secteur tant que son chrono est indisponible. S1, S2 et S3 gardent chacun leur colonne.
- **Garder le delta si le tour est invalide** conserve le delta en direct si RaceRoom le fournit. Si le jeu cesse de l’envoyer, le HUD garde la dernière valeur disponible du même tour.
- **Clic gauche maintenu + glisser** déplace le widget depuis toute sa surface, y compris les bords et les zones transparentes.
- **Molette seule**, au-dessus d’un widget déverrouillé, le redimensionne sur les deux axes. Dans le panneau de personnalisation, utilisez la molette au-dessus de **Largeur** ou **Hauteur** pour ne modifier que cette dimension.
- **Clic droit sur l’icône Taaque HUD** près de l’horloge, puis **Quitter Taaque HUD**, ferme l’application. Le raccourci **Ctrl + Maj + F9** ferme aussi le HUD.

La disposition est sauvegardée dans `%LOCALAPPDATA%\Taaque HUD\layout.json`. Une fois le mode édition désactivé, les clics passent au jeu.

## Passage des rapports

Le MoTeC affiche le régime moteur et la vitesse en km/h sous le rapport. Il apprend en piste la puissance à plein gaz et les démultiplications estimées pour la voiture en cours. À vitesse égale, il cherche le régime auquel le rapport suivant fournit plus de puissance. Tant que les deux rapports et le croisement ne sont pas suffisamment couverts, il utilise le repère de régime du jeu, ou 92 % du régime maximal si ce repère manque. L’apprentissage est réinitialisé après un retour hors piste ou un changement de voiture ou de session.

Dans **Personnaliser le HUD → MoTeC → Seuils**, réglez la plage autour de la cible (±200 tr/min par défaut). Le régime passe en jaune dans la plage, puis en rouge au-dessus. Le curseur **Alerte avant le rupteur** règle de 0 à 1 500 tr/min l’avance du rouge sur le régime maximal transmis par RaceRoom, par pas de 25 tr/min et avec 200 tr/min par défaut. Cette alerte reste prioritaire, même au dernier rapport ou sans cible de passage.

## Informations de course

Le widget **Info de course** affiche les alertes de tour actuel et de prochain tour invalidé, le niveau et le pourcentage de contrôle de traction, ainsi que les points d’incident et la limite du serveur lorsque RaceRoom les fournit. Déplacez-le ou masquez-le dans **Personnaliser le HUD → Info de course**. Le **Mode test** permet de voir le compteur et les alertes simulées.

## Chronos

Tous les chronos utilisent le format `min:sec.mmm`. Le delta indique aussi le signe de l’écart.

- **Meilleur tour** affiche le meilleur chrono global de la session.
- **Delta** utilise le meilleur tour personnel comme référence. Un retard remplit la barre vers la gauche en rouge et une avance la remplit vers la droite en vert. La barre atteint le bord à deux secondes. Les trois secteurs sont affichés juste sous la barre. Le vert indique une amélioration sur le secteur correspondant du meilleur tour global et le violet un nouveau record de secteur dans la session.
- **Temps est.** ajoute le delta courant au meilleur tour personnel. **Dernier tour** affiche le chrono du tour précédent transmis par RaceRoom. Ces deux lignes se déplacent avec le delta et les secteurs.

## MoTeC

Le rapport engagé s’affiche au centre du demi-cercle, avec **N** au point mort et **R** en marche arrière. La jauge signale la plage de changement de rapport configurée dans **MoTeC → Seuils**. Dans **MoTeC → Couleurs**, personnalisez les trois états avec les curseurs RVB et l’aperçu.

Dans **MoTeC → Fond**, ajustez la couleur RVB et l’opacité de 0 à 100 % indépendamment des couleurs de la jauge.

## Pneus

Chaque pneu affiche sa pression en kPa et son usure. Les températures extérieure, milieu et intérieure sont placées au-dessus des pneus avant et sous les pneus arrière. Les freins sont affichés à gauche et à droite. Les températures sont en °C, avec du bleu à froid, du vert dans la plage et du rouge à chaud selon les seuils de RaceRoom. Le liseré rouge autour d’un pneu perd en intensité quand son niveau de poussière diminue. Dans **Personnaliser le HUD → Pneus**, réglez la visibilité et les dimensions du widget.

Dans le même panneau, sélectionnez **Froid**, **En plage** ou **Chaud** pour régler la couleur de cette plage des pneus avec les curseurs RVB.

## Pédales

La durée affichée est réglable de 2 à 30 secondes (6 par défaut). L’accélérateur, le frein, le contrôle de traction et l’ABS ont chacun une couleur personnalisable dans **Personnaliser le HUD → Pédales**. Les interventions gardent leur couleur dans l’historique et les réglages sont sauvegardés.

## Carburant

Le tableau affiche le carburant en litres et l’énergie virtuelle en pourcentage lorsque la voiture la fournit. Il présente la consommation par tour, celle du dernier tour complet observé et l’autonomie estimée. En course, il estime aussi la quantité nécessaire jusqu’à l’arrivée et l’appoint à ajouter. Les mesures indisponibles apparaissent sous forme de tirets. Le widget est réglable dans **Personnaliser le HUD → Carburant**.

Le tableau s’efface quand la consommation de carburant est désactivée dans la session.

## Informations générales

Le widget affiche la cartographie moteur (EM), le pourcentage de freinage à l’avant (BB), les réglages d’ABS et de contrôle de traction, la température moteur et l’état des phares, du DRS et du Push-to-Pass. Les alertes d’ABS et de traction se colorent pendant une intervention. Le widget est réglable dans **Personnaliser le HUD → Informations**.

**Session** compte les tours terminés. **Relais** compte les tours depuis le dernier arrêt aux stands observé, ou depuis l’ouverture du HUD si le relais était déjà en cours et que son début est inconnu.

## Radar et feux de départ

Le radar indique les voitures proches. Une voiture devient rouge et déclenche un bip dans la zone d’alerte, jusqu’à 4,5 m sur le côté et 9 m devant ou derrière. Le bip est désactivable dans **Personnaliser le HUD → Radar**.

Dans le même panneau, **Radar rond** affiche une zone circulaire de 30 m de rayon. **Masquer sans adversaire à portée** cache le radar quand sa zone est vide, même en mode édition. L’aperçu du radar reste visible dans le panneau de personnalisation.

Les **Feux de départ** apparaissent uniquement au début d’une course, pendant le compte à rebours et les deux secondes qui suivent le vert. Pour essayer le radar, le bip et les feux hors piste, activez **Mode test** dans le menu de l’icône Taaque HUD près de l’horloge. Les données du mode test sont simulées.

[API de mémoire partagée RaceRoom](https://github.com/kwstudios-sweden/r3e-api/blob/e57a72fcafd74fcb1b0e7b5ca38a1a0aa59d74cb/sample-c/src/r3e.h)
