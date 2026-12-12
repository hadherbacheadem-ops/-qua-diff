# Random Wave Challenges

Génère des wave challenges aléatoires à l'infini.

## Menu
Bouton **Wave** en bas du menu principal.

- **Mode** : Classique, Spam, Unorthodox, Mixte, Dual, **Rythme**.
- **Difficulté**, **longueur**, **vitesse**, **mini wave**, **vitesse variable**, **synchro musique**, **chanson**.
- **Aperçu** du niveau avant de jouer : couloir, trajectoire, portails, chanson, durée.
- **Musique custom** : entre l'ID d'une musique Newgrounds ou de la bibliothèque de GD, puis **Télécharger**. Elle remplace la chanson officielle dans tous les modes du menu. Les flèches de chanson reviennent aux chansons officielles.
- **Seed** : vide = hasard ; « Hasard » tire une nouvelle seed, « Copier » la met dans le presse-papier.
- **Défi du jour** : le même niveau pour tout le monde aujourd'hui, avec ton record.
- **Survie** : des étapes de plus en plus dures, 5 vies pour toute la partie. Le mode entraînement ne compte pas.
- **Debug** : niveau catalogue des objets utilisés, pour vérifier le rendu.

## Mode Rythme
Le tracé suit les attaques de la musique : chaque temps fort devient un virage.
- La première fois, la musique est décodée et analysée (quelques secondes, annulable). Le résultat est mis en cache : ensuite c'est instantané.
- **Calage** (−300 à +300 ms) : si les virages arrivent trop tôt par rapport au son, augmente-le ; trop tard, diminue-le.
- Le défi du jour et la survie n'utilisent pas ce mode.

## En jeu
- Menu pause : **Nouveau**, **Sauver** (copie dans tes niveaux créés), **Copier seed**.
- Écran de fin : **Suivant** ; en survie, l'étape suivante se lance toute seule.

Avec une seed et les mêmes réglages, on obtient exactement le même niveau, sur toutes les plateformes.
