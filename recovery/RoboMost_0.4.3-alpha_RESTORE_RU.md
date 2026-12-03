# Исходники RoboMost 0.4.3-alpha для Windows

Эта ветка хранит полный патч исходников выпуска поверх дерева 0.4.2-alpha. Для восстановления в новой копии репозитория:

```sh
git fetch origin backup/0.4.3-windows
git switch --detach ebf1d127efa43815d9f7ea727c5e1ca1ac0f17db
git show FETCH_HEAD:recovery/RoboMost_0.4.3-alpha_source.patch.gz | gzip -dc | git apply --index
git write-tree
```

После применения патча ожидается дерево Git `e54ef4be785928d0d92c06503cd45f90c8797d66`. Патч включает все 46 файлов, изменённых между выпусками, и проверен на побайтовое восстановление дерева.