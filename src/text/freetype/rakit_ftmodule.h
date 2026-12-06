/*
 * The FreeType modules of Rakit UI: TrueType and CFF fonts, and the renderers
 * for SDF and for coverage. FT_CONFIG_MODULES_H names this file
 * (cmake/RakitTextDependencies.cmake).
 */
FT_USE_MODULE(FT_Driver_ClassRec, tt_driver_class)
FT_USE_MODULE(FT_Driver_ClassRec, cff_driver_class)
FT_USE_MODULE(FT_Module_Class, psaux_module_class)
FT_USE_MODULE(FT_Module_Class, psnames_module_class)
FT_USE_MODULE(FT_Module_Class, pshinter_module_class)
FT_USE_MODULE(FT_Module_Class, sfnt_module_class)
FT_USE_MODULE(FT_Renderer_Class, ft_smooth_renderer_class)
FT_USE_MODULE(FT_Renderer_Class, ft_sdf_renderer_class)
FT_USE_MODULE(FT_Renderer_Class, ft_bitmap_sdf_renderer_class)
