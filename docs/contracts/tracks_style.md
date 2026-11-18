# tracks_style.h contracts

Optional projection of property tracks into schema and extension values.

## `rmgui_track_property_t`

Four arbitrary channel IDs. Scalar properties use channel[0]; colours use
normalized Q16 red, green, blue and alpha, independently clamped to [0, ONE].

## `rmgui_tracks_style_field`

Apply one field to a caller-owned paint snapshot. Integer and named-enum
fields floor Q16 to an integer, rejecting values outside the row's range;
colours round normalized channels to bytes. Numeric bases must fit signed
Q16 integers (-32768..32767). References are resolved then replaced by a
literal. NULL, non-schema rows or invalid values return -1 unchanged; 0
succeeds. Cross-field validation remains the host's responsibility.

## `rmgui_tracks_ext_property`

Apply one resolved extension property. LENGTH channels and bases use device
pixels; scale_percent (1..400) must match its resolve. Scalar bases must fit
-32768..32767. INT/LENGTH and ENUM outputs are checked against the registry
descriptor (length bounds scale and round like resolve). No authored state,
references or descriptors change. Required NULL, missing property, invalid
kind/scale/value returns -1 unchanged; 0 succeeds. Colours use the same
normalized channels as style_field.
