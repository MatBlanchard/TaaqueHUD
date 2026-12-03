# Consignes du projet

## Vérification de la version GitHub

Après chaque évolution du HUD, vérifiez que la dernière release publique de `MatBlanchard/TaaqueHUD` correspond à la dernière version compilée et validée localement.

1. Comparez le tag de la dernière release à `updater::currentVersion` dans `updater.hpp`. Vérifiez que le tag contient les sources qui ont servi à compiler l’exécutable local.
2. Téléchargez `TaaqueHUD.exe` depuis la dernière release. Vérifiez que son empreinte SHA-256 correspond à celle de l’exécutable local et à celle de `downloads/TaaqueHUD.sha256` dans le tag, utilisée pour la mise à jour automatique.
3. En cas d’écart, indiquez quelle version est disponible en ligne et quelle version est prête localement. Si la tâche comprend la publication, suivez les étapes du [README](README.md), puis vérifiez de nouveau le tag et le téléchargement public.
