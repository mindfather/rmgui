@include native_blur.glsl
@include native_cheap.glsl
@include native_quad.glsl
@program cheap native_quad_vs native_quad_fs
@include native_gradient.glsl
@program field native_field_vs native_field_fs
@program field_cached native_field_cached_vs native_field_cached_fs
@include native_image.glsl
@program paint_nearest native_image_vs native_image_nearest_fs
@program paint_filtered native_image_vs native_image_filtered_fs
@include native_geometry.glsl
@program geometry native_geometry_vs native_geometry_fs
@program polygon native_polygon_vs native_polygon_fs
@include native_effects.glsl
@program effects native_effects_vs native_effects_fs
@program blur native_blur_vs native_blur_fs
@program blur_surface native_blur_surface_vs native_blur_surface_fs
