Scriptname AGHallWard extends ObjectReference
{The ward over the barrow's gate (Guild Secrets): vanilla's Labyrinthian ward mesh on the hall's own moving static. The mesh's
first sequence, animIdle01, holds every layer at zero opacity, and that is what shows when its 3D loads; animTrans01 fades it in,
animIdle02 is its loop, animTrans02 fades it out. Vanilla's own ward (MG07LabyrinthianBarrierScript) starts its loop from OnLoad
once the 3D is there, as this does. The quest's DropWard plays the fade out, then disables it.}

Event OnLoad()
	Int i = 0
	While !Is3DLoaded() && i < 20
		Utility.Wait(0.25)
		i += 1
	EndWhile
	PlayGamebryoAnimation("animIdle02", True)
EndEvent
