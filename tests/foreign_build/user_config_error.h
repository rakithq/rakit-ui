/* A user config file that stops the build: the test rakit_ui_user_config_read
 * finds this message in the build output, so the library includes the file
 * that RKUI_USER_CONFIG names. */
#error "rakit test: the library reads the user config file"
