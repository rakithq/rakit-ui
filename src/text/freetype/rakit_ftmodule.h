/*
 * The FreeType modules of Rakit UI: TrueType and CFF fonts, and the
 * auto-hinter for light hinting. The library reads glyph outlines and makes
 * the glyph images itself (src/text/sdf.cpp, src/text/coverage.cpp), so it
 * needs no renderer module. FT_CONFIG_MODULES_H names this file
 * (cmake/RakitTextDependencies.cmake).
 */
FT_USE_MODULE(FT_Module_Class, autofit_module_class)
FT_USE_MODULE(FT_Driver_ClassRec, tt_driver_class)
FT_USE_MODULE(FT_Driver_ClassRec, cff_driver_class)
FT_USE_MODULE(FT_Module_Class, psaux_module_class)
FT_USE_MODULE(FT_Module_Class, psnames_module_class)
FT_USE_MODULE(FT_Module_Class, pshinter_module_class)
FT_USE_MODULE(FT_Module_Class, sfnt_module_class)
