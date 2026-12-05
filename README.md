# Taaque HUD pour RaceRoom

[Télécharger TaaqueHUD.exe pour Windows x64](https://github.com/MatBlanchard/TaaqueHUD/releases/latest/download/TaaqueHUD.exe)

HUD Windows x64 écrit en C++17 avec Win32. Il lit la mémoire partagée `$R3E` de RaceRoom (API 3.6).

## Lancement

À partir de la version 1.1.0, le HUD vérifie automatiquement les nouvelles releases GitHub au démarrage. Lorsqu’une version plus récente est disponible, il télécharge l’exécutable, contrôle son empreinte SHA-256 et redémarre après l’installation. Sans connexion ou si le fichier ne peut pas être vérifié, la version installée démarre normalement.

Pour publier une mise à jour, incrémentez `currentVersion` dans `updater.hpp`, compilez, puis incluez `downloads/TaaqueHUD.exe` et son empreinte SHA-256 minuscule dans `downloads/TaaqueHUD.sha256` dans le commit marqué par le tag de release `vMAJEUR.MINEUR.CORRECTIF`.

Double-cliquez sur `TaaqueHUD.exe`. L’exécutable fonctionne sans Python. Lancez RaceRoom en mode fenêtré sans bordure pour afficher les widgets par-dessus le jeu.

Les widgets apparaissent en piste quand RaceRoom est visible et devant les autres fenêtres sur son écran. Ils restent affichés si une autre application est active et que le jeu reste dégagé. Ils se masquent si le Bureau Windows est actif, si le jeu est recouvert ou minimisé, dans les menus, au garage, en pause ou pendant un replay.

Dans la liste des profils, utilisez les flèches d’**Écran du HUD** pour placer tous les widgets sur un moniteur, même si RaceRoom tourne sur un autre. Le choix reste mémorisé sur ce PC. **Placement libre** permet de répartir les widgets entre les écrans. Si l’écran choisi est déconnecté, le HUD utilise l’écran principal et revient à l’écran choisi quand Windows le détecte à nouveau.

Le menu de l’icône Taaque HUD propose **Ouvrir le dossier des journaux**. Le fichier `timing.log` enregistre les resets, les changements de visibilité, le chrono et le delta brut de RaceRoom ainsi que le delta affiché. Il signale aussi les retards de rafraîchissement et les appels lents au pilote du volant. Si une fenêtre recouvre le jeu, le journal indique son exécutable, sa classe et les dimensions du recouvrement. Il reste sur le PC. Au-delà de 1 Mio, le journal précédent est conservé dans `timing.previous.log`.
Une seule instance du HUD peut tourner dans la session Windows.

Au lancement, le HUD ouvre la liste des profils, même si elle est vide. Cliquez sur un profil pour l’activer et accéder à ses réglages, puis sur **Retour aux profils** pour revenir à la liste. **Nouveau profil** ouvre un profil nommé avec les réglages par défaut. **Copier le profil actif** reprend les réglages actuels. Chaque profil peut être renommé, exporté ou importé en JSON. Le HUD restaure le dernier profil utilisé. Relancer l’exécutable rouvre la liste dans l’instance active.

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
- **Personnaliser le HUD**, à gauche de l’écran quand les widgets sont déverrouillés, ouvre la liste des profils. Cliquez sur un profil, puis choisissez le widget à régler dans la colonne de gauche.
- Pour déplacer la fenêtre de réglages, maintenez le clic gauche sur sa barre de titre et faites-la glisser. La position reste mémorisée jusqu’à la fermeture du HUD.
- **Réglages par défaut** rétablit la position, les dimensions et les options du widget sélectionné après confirmation.
- Dans **Barre delta**, réglez la largeur et la hauteur séparément, choisissez les éléments affichés et personnalisez les couleurs de l’avance, du retard, des secteurs améliorés, des records, du texte et du repère de la barre. Sélectionnez une couleur puis ajustez ses trois curseurs RVB. Le panneau affiche un aperçu des réglages.
- Dans **Barre delta → Polices**, choisissez séparément la police et la taille de la valeur du delta, des secteurs, du temps estimé et du dernier tour. Le widget s’ajuste à la hauteur du contenu.
- Dans **Mode du delta**, cliquez sur le nom de la référence pour choisir le mode par défaut du profil. **Associer une touche** permet de faire défiler en piste **Meilleur tour session**, **Dernier tour valide** et **Record personnel** avec le clavier ou le volant, même si une autre fenêtre a le focus. Le widget affiche la référence active et son chrono. Vous pouvez le déplacer, le redimensionner ou le masquer séparément.
- Le mode **Dernier tour valide** compare au dernier tour valide connu. Si RaceRoom ne fournit plus ce chrono et que le HUD n’en a pas enregistré, il utilise le meilleur tour personnel de la session.
- Le mode **Record personnel** conserve sur ce PC le meilleur tour valide enregistré avec sa trace complète pour chaque combinaison de circuit, tracé et voiture. Pendant la session, il utilise aussi le meilleur temps personnel fourni par RaceRoom s’il est plus rapide que le record enregistré. Il est commun aux profils d’affichage. L’écart en direct utilise la trace du record ou le delta de RaceRoom quand celui-ci compare ce même chrono. Le widget affiche **Trace à enregistrer** si seuls les secteurs d’un ancien record sont disponibles. En mode **Dernier tour valide**, le symbole `≈` signale un écart estimé d’après les secteurs.
- Le secteur en cours affiche son chrono en direct et les secteurs suivants restent masqués. Activez **Secteurs chronométrés seulement** pour masquer aussi le secteur en cours si son chrono est indisponible. S1, S2 et S3 gardent chacun leur colonne.
- **Garder le delta si le tour est invalide** est activé par défaut. Le HUD affiche le delta de RaceRoom en direct. Si ce delta manque, il peut l’estimer à partir du chrono, de la position sur le circuit et du meilleur tour personnel.
- **Clic gauche maintenu + glisser** déplace le widget depuis toute sa surface, y compris les bords et les zones transparentes.
- **Molette seule**, au-dessus d’un widget déverrouillé, le redimensionne sur les deux axes. Dans le panneau de personnalisation, utilisez la molette au-dessus de **Largeur** ou **Hauteur** pour ne modifier que cette dimension.
- **Clic droit sur l’icône Taaque HUD** près de l’horloge, puis **Quitter Taaque HUD**, ferme l’application. Le raccourci **Ctrl + Maj + F9** ferme aussi le HUD.

La disposition est sauvegardée dans `%LOCALAPPDATA%\Taaque HUD\layout.json`. Une fois le mode édition désactivé, les clics passent au jeu.

## Passage des rapports

Le MoTeC affiche le régime moteur et la vitesse en km/h sous le rapport. Il calcule la puissance moteur à partir du couple et du régime à plein gaz. Il apprend les démultiplications pour comparer les rapports à vitesse égale et trouver le régime où le rapport suivant fournit davantage de puissance moteur.

Jusqu’à ce que les deux rapports aient été suffisamment observés autour du croisement, le MoTeC utilise le repère du jeu, ou 92 % du régime maximal si ce repère manque. L’apprentissage est réinitialisé après un retour hors piste ou un changement de voiture, de session ou de cartographie moteur.

Dans **Personnaliser le HUD → MoTeC → Seuils**, réglez la plage autour de la cible (±200 tr/min par défaut). Le régime passe en jaune dans la plage, puis en rouge au-dessus. Le curseur **Alerte avant le rupteur** règle de 0 à 1 500 tr/min l’avance du rouge sur le régime maximal transmis par RaceRoom, par pas de 25 tr/min et avec 200 tr/min par défaut. Cette alerte reste prioritaire, même au dernier rapport ou sans cible de passage.

Le curseur **Rouge clignotant** règle séparément l’avance du clignotement avant le rupteur, de 0 à 1 500 tr/min par pas de 25 tr/min. Par défaut, le MoTeC clignote à 100 tr/min du rupteur. Ce réglage est mémorisé par profil et le clignotement est visible dans l’aperçu.

## Informations de course

Le widget **Info de course** affiche les alertes de tour actuel et de prochain tour invalidé, ainsi que les points d’incident et la limite du serveur lorsque RaceRoom les fournit. Le contrôle de traction s’affiche pendant cinq secondes après un changement de niveau, ou de pourcentage si RaceRoom ne fournit aucun niveau. Déplacez ou masquez le widget dans **Personnaliser le HUD → Info de course**. Le **Mode test** permet de voir les changements et alertes simulés.

## Chronos

Tous les chronos utilisent le format `min:sec.mmm`. Le delta indique aussi le signe de l’écart.

- **Delta** utilise le meilleur tour personnel comme référence. Un retard remplit la barre vers la gauche en rouge et une avance la remplit vers la droite en vert. La barre atteint le bord à deux secondes. Les trois secteurs sont affichés juste sous la barre. Le vert indique une amélioration sur le secteur correspondant du meilleur tour global et le violet un nouveau record de secteur dans la session.
- Au passage de la ligne, les secteurs du tour terminé restent affichés cinq secondes. Le HUD affiche ensuite les temps des secteurs terminés du nouveau tour et le chrono en direct de son secteur en cours.
- Si RaceRoom arrête le chrono officiel après une sortie de piste, le HUD poursuit le chronométrage avec l’horloge de simulation. Le secteur touché s’affiche en rouge à sa fin.
- Après **Recommencer**, le widget Delta se masque pendant l’élan. Le delta revient avec le nouveau chrono et les secteurs réapparaissent à mesure qu’ils sont chronométrés.
- **Temps est.** ajoute le delta courant au temps du tour de référence sélectionné. **Dernier tour** s’affiche quand RaceRoom confirme la validité du tour précédent. Si le chrono total manque, le HUD le récupère au dernier secteur. Ces deux lignes se déplacent avec le delta et les secteurs.
- **Meilleur tour** affiche le meilleur chrono personnel de la session.
- Le widget **Dernier tour** affiche ce même chrono au format `min:ss.mmm` et se place indépendamment de la barre delta. Sa visibilité se règle dans le profil.

## MoTeC

Le rapport engagé s’affiche au centre du demi-cercle, avec **N** au point mort et **R** en marche arrière. La jauge signale la plage de changement de rapport configurée dans **MoTeC → Seuils**. Dans **MoTeC → Couleurs**, personnalisez les trois états avec les curseurs RVB et l’aperçu.

Dans **MoTeC → Fond**, ajustez la couleur RVB et l’opacité de 0 à 100 % indépendamment des couleurs de la jauge.

## Pneus

Chaque pneu affiche sa pression en kPa et son pourcentage restant, de 100 % à 0 %. Les températures extérieure, milieu et intérieure sont placées au-dessus des pneus avant et sous les pneus arrière. Les freins sont affichés à gauche et à droite. La couleur passe progressivement du bleu au vert sur les 15 °C précédant la plage de RaceRoom, puis du vert au rouge dans les 15 °C qui la dépassent. Le liseré rouge autour d’un pneu perd en intensité quand son niveau de poussière diminue. Dans **Pneus**, l’onglet **Couleurs** règle les trois couleurs et l’onglet **Polices** règle les tailles de la pression, du pourcentage et des températures des pneus et des freins.

Dans le même panneau, sélectionnez **Froid**, **En plage** ou **Chaud** pour régler la couleur de cette plage des pneus avec les curseurs RVB.

## Pédales

Le widget **Pédales** affiche en direct l’enfoncement de l’embrayage, du frein et de l’accélérateur, dans cet ordre. Dans les réglages du widget, **Barres verticales** affiche les trois pédales côte à côte, avec un remplissage du bas vers le haut. **Couleurs des barres** permet de choisir la couleur de chaque pédale. L’orientation et les couleurs sont sauvegardées dans le profil.

Dans **Télémétrie**, la durée du graphique est réglable de 2 à 30 secondes (6 par défaut). L’accélérateur, le frein, le contrôle de traction et l’ABS ont chacun une couleur personnalisable. Les interventions gardent leur couleur dans l’historique et les réglages sont sauvegardés.

## Carburant

Le tableau affiche le carburant en litres et l’énergie virtuelle en pourcentage lorsque la voiture la fournit. Il présente la consommation par tour, celle du dernier tour complet observé et l’autonomie estimée. En course, il estime aussi la quantité nécessaire jusqu’à l’arrivée et l’appoint à ajouter. Les mesures indisponibles apparaissent sous forme de tirets. Le widget est réglable dans **Personnaliser le HUD → Carburant**.

Le tableau s’efface quand la consommation de carburant est désactivée dans la session.

## Informations générales

Le widget affiche la cartographie moteur (EM), le pourcentage de freinage à l’avant (BB), les réglages d’ABS et de contrôle de traction, la température moteur et l’état du DRS et du Push-to-Pass. L’icône des phares s’allume en bleu quand les feux sont allumés et clignote pendant un appel de phare. Les alertes d’ABS et de traction se colorent pendant une intervention. Le widget est réglable dans **Personnaliser le HUD → Informations**.

**Session** cumule les tours confirmés valides par RaceRoom pendant le suivi de la session, y compris avant **Recommencer**. **Relais** repart à zéro après **Recommencer** ou un arrêt aux stands, et compte tous les tours terminés du relais en cours.

## Radar et feux de départ

Le radar indique les voitures proches. Une voiture devient rouge dans la zone d’alerte visuelle, jusqu’à 4,5 m sur le côté et 9 m devant ou derrière. Le son sélectionné se répète tant qu’une voiture est à portée. Son niveau évolue linéairement en dBFS selon la proximité du véhicule le plus proche, du **Niveau minimum** au bord de la portée au **Niveau maximum** au centre. Les deux réglages vont de −60 à −6 dBFS, avec −40 et −21 dBFS par défaut.

Dans **Radar**, le menu déroulant **Son du radar** contient quinze choix, dont cinq sons longs de 235 à 520 ms. **Écouter au niveau max.** permet d’essayer le son et le volume choisis. Le son et les niveaux sont sauvegardés par profil. **Bip de proximité** permet de couper l’alerte en piste.

Dans le même panneau, **Radar rond** affiche une zone circulaire de 30 m de rayon. **Masquer sans adversaire à portée** cache le radar quand sa zone est vide, même en mode édition. L’aperçu du radar reste visible dans le panneau de personnalisation.

Les **Feux de départ** apparaissent pendant le compte à rebours et les deux secondes qui suivent le vert. En piste, cliquez sur **Lancer le test** au bas de la liste des profils pour afficher tous les widgets avec des données simulées. Rouvrez **Personnaliser le HUD** et cliquez sur **Arrêter le test** pour retrouver l’affichage du profil et la télémétrie de la session.

## Relatif et dégâts

**Relatif** affiche les pilotes les plus proches devant et derrière selon leur position sur la piste. Chaque côté se règle de 0 à 10 dans le profil, avec trois pilotes par défaut. En course, le nom d’un pilote qui vous prend un tour s’affiche en rouge, et celui d’un pilote à qui vous prenez un tour en bleu. Le fond de l’icône de catégorie est rouge pour une catégorie supérieure et bleu pour une catégorie inférieure à la vôtre. Le signe indique la position relative et `~` signale un écart estimé. Le HUD charge les icônes de catégorie depuis RaceRoom et affiche le nom de la catégorie si le logo est indisponible.

**Dégâts** indique les pourcentages du moteur, de la transmission, de l’aérodynamique et de la suspension. Un élément intact affiche 0 %. Un tiret indique une valeur indisponible. Le widget se masque quand RaceRoom ne fournit aucune valeur de dégâts.

[API de mémoire partagée RaceRoom](https://github.com/kwstudios-sweden/r3e-api/blob/e57a72fcafd74fcb1b0e7b5ca38a1a0aa59d74cb/sample-c/src/r3e.h)
