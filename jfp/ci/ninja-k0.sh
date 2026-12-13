#!/bin/sh
# CI uniquement : continue apres les erreurs pour lister toutes les erreurs de compilation.
exec ninja -k 0 "$@"
