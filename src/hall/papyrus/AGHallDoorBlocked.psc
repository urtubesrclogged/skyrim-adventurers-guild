Scriptname AGHallDoorBlocked extends ObjectReference
{The Guild Hall's real load doors (the front and back doors, the Whiterun dragon door). While a door's outside half is not
there (the hall not placed in this game), the DLL blocks the inside door's activation; activated then, this takes the player
out by the foot of its stair instead of the teleport. Unblocked, the door is a plain load door and this does nothing.}

AGHallTravel Property Travel Auto

Event OnActivate(ObjectReference akActionRef)
	If akActionRef == Travel.PlayerRef && IsActivationBlocked()
		Travel.GoOutBlocked(Self)
	EndIf
EndEvent
