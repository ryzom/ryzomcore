# pipeline_max_node_mesh

Gives a node of a `.max` file a mesh in place of its object, without the modelling program. For a node whose object no
longer gives the mesh it was made for: a compound object that today's version of the program computes in another way than
the version it was made in, under a modifier that recorded its edits on the old result. The mesh comes from elsewhere: an
export, a collision mesh, another file.

```
pipeline_max_node_mesh set <file.max> <out.max> <node name> <mesh.txt>
pipeline_max_node_mesh get <file.max> <node name>
```

`set` writes the scene to another file, in which the node has an Editable Mesh that holds the mesh, in the object space of
the node, in place of its object and the modifiers on it. The node keeps its name, transform, object offset, material,
layer, flags and application data. `get` writes the mesh of a node whose object is an Editable Mesh without modifiers, in
the same form.

Exit codes: 0 done; 1 the file, the node or the mesh is refused (the error line names the file and says why and the remedy,
nothing is written); 2 wrong command line.

## The mesh as text

```
# '#' starts a comment
node_mesh 1 <vertices> <faces>
v <index> <x> <y> <z>
f <index> <v0> <v1> <v2> <material id> <smoothing groups> <edge 0-1> <edge 1-2> <edge 2-0>
```

`mesh_text.h` describes each field. The material id is the one the file stores: the modelling program shows one more, a
collision mesh (`.cmb`) and the exporters have the stored one.

## What changes in the file

One stored reference of the node, two new objects (the mesh, and the controller every Editable Mesh has), and the saver
records every tool writes. No object is renumbered, and every other object and stream is byte for byte what a save of the
file by a tool writes. The old object, its modifiers and their controllers stay in the file, used by nothing; the
modelling program opens the file without a message, and leaves them out when it saves it (`pipeline_max/node_mesh.h` says
why they are not taken out here, and lists what is refused).

## After a repair

- Compare the exports of the node before and after: the shape, collision and glTF exporters read the new mesh.
- Open the file in the modelling program once.
- `pipeline_max_clean_saver --check <out.max>` says whether the file names a person or a licence.
