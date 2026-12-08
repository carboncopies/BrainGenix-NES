# Blender for Netmorph `.blend` output

Netmorph can save the networks it grows as a gzipped Blender file (`net.obj.blend.gz`) when the model asks for it
with `outattr_make_full_blend=true;`. NES makes that file with a Blender installed on the NES server, in background
mode (`-b`), so no display is needed.

NES never runs a Blender named by the client. A `blender_exec_path` in the model is ignored (models written for
running Netmorph by hand may keep it). If the NES server has no Blender, NES refuses a model that asks for `.blend`
output and its reply says why. Without `outattr_make_full_blend=true`, Netmorph still writes the `.obj` output.

## Setting up Blender on the NES server

1. Download the Linux build of Blender 4.x from <https://www.blender.org/download/> (the team uses 4.1.1;
   Netmorph's Blender script needs at least 3.2 for its OBJ importer).
2. Unpack it in the standard place, where NES looks by default:

   ```bash
   sudo mkdir -p /opt/BrainGenix
   sudo tar -xf blender-4.1.1-linux-x64.tar.xz -C /opt/BrainGenix
   sudo ln -sfn /opt/BrainGenix/blender-4.1.1-linux-x64 /opt/BrainGenix/blender
   ```

   so that `/opt/BrainGenix/blender/blender` is the Blender program.

   Or put it anywhere else and name it in NES's config file (`NES.yaml`, next to the NES binary):

   ```yaml
   Netmorph_BlenderPath: /path/to/blender-4.1.1-linux-x64/blender
   ```

3. Check that it runs without a display, as the OS account that runs NES:

   ```bash
   /opt/BrainGenix/blender/blender -b --version
   ```

NES looks for Blender again at each Netmorph request, so this works without restarting NES. At startup NES logs which
Blender it found, or why it found none.

## Why NES doesn't run the client's Blender

Netmorph starts Blender through the shell. Running a program path sent by a client would let anyone who can log in
run any command on the server. For the same reason, NES's Netmorph ignores `include=<file>` in models from clients:
it would read files on the server.
