/* CPU-only Theme settings. SD is accessed only in the sweep/UI thread.
 * A preview is never written until Apply; all exit paths restore it on Back.
 * FatFs and LCD scratch are mutually exclusive. No LCD calls while mounted. */
#define THEME_FILE "/Settings/themes.ini"
#define THEME_TMP  "/Settings/themes.tmp"
#define THEME_BAK  "/Settings/themes.bak"
static H4_UI_CCM_ZERO breeze_theme_page_t theme_page;
static H4_UI_CCM_ZERO breeze_theme_t theme_saved, theme_candidate;
static H4_UI_CCM_ZERO char theme_preview_name[BREEZE_THEME_NAME];
static H4_UI_CCM_ZERO uint16_t theme_page_index;
static H4_UI_CCM_ZERO bool theme_editing;

// A second FIL fits in the existing SPI/LCD scratch, before the original FIL.
// Keep the FatFs sector windows in SRAM, not in CPU-only CCM.
_Static_assert(3*BREEZE_THEME_CHUNK + 2*sizeof(FIL) + sizeof(FATFS) + 4 <= sizeof(spi_buffer),
               "Theme transaction fits shared FatFs workspace");
#define theme_temp_file ((FIL *)((uint8_t *)fs_file-sizeof(FIL)))
static bool theme_temp_write(void *ctx,const char *buf,unsigned len) {
  UINT n=0;
  return f_write((FIL *)ctx,buf,len,&n)==FR_OK && n==len;
}
static bool theme_equal(const breeze_theme_t *a,const breeze_theme_t *b) {
  // Ignore the trailing alignment byte.
  return !memcmp(a,b,offsetof(breeze_theme_t,overlay_opacity)+1);
}
static bool theme_read_page(unsigned page) {
  if (breeze_usb_storage_active()) {memset(&theme_page,0,sizeof(theme_page));theme_page_index=0;return false;}
  lcd_bulk_finish();
  bool ok=false;
  if (f_mount(fs_volume,"",1)==FR_OK &&
      f_open(fs_file,THEME_FILE,FA_OPEN_EXISTING|FA_READ)==FR_OK) {
    ok=breeze_theme_list(theme_sd_read,NULL,(char *)spi_buffer,page,&theme_page)==THEME_OK;
    if (f_close(fs_file)!=FR_OK) ok=false;
  }
  f_mount(NULL,"",0);
  if (!ok) {memset(&theme_page,0,sizeof(theme_page));theme_page_index=0;}
  else theme_page_index=(uint16_t)page;
  return ok;
}
static bool theme_read_preview(const char *name) {
  if (breeze_usb_storage_active()) return false;
  lcd_bulk_finish();
  bool ok=false;
  if (f_mount(fs_volume,"",1)==FR_OK &&
      f_open(fs_file,THEME_FILE,FA_OPEN_EXISTING|FA_READ)==FR_OK) {
    ok=breeze_theme_read_named(theme_sd_read,theme_sd_rewind,NULL,(char *)spi_buffer,
                               &theme_candidate,name)==THEME_OK;
    if (f_close(fs_file)!=FR_OK) ok=false;
  }
  f_mount(NULL,"",0);
  if (ok) {
    breeze_theme=theme_candidate;
    strcpy(theme_preview_name,name);
    menu_invalidate_display();
  }
  return ok;
}
// Returns success only when the on-disk active value is confirmed. Never
// truncate the original. Existing transaction files are left untouched.
static bool theme_disk_save_active(void) {
  if (breeze_usb_storage_active()) return false;
  lcd_bulk_finish();
  bool ok=false, source_open=false, temp_open=false, temp_owned=false;
  if (f_mount(fs_volume,"",1)!=FR_OK) goto done;
  if (f_open(fs_file,THEME_FILE,FA_OPEN_EXISTING|FA_READ)!=FR_OK) goto done;
  source_open=true;
  // Verify that the SD has not changed since Preview. A stale selection
  // must not be committed to a different file/palette.
  if (breeze_theme_read_named(theme_sd_read,theme_sd_rewind,NULL,(char *)spi_buffer,
      &theme_candidate,theme_preview_name)!=THEME_OK || !theme_equal(&breeze_theme,&theme_candidate)) goto done;
  char disk_name[BREEZE_THEME_NAME];
  if (!theme_sd_rewind(NULL)) goto done;
  breeze_theme_result_t current=breeze_theme_read(theme_sd_read,theme_sd_rewind,NULL,(char *)spi_buffer,
      &theme_candidate,disk_name);
  if (current==THEME_IO || current==THEME_VERSION) goto done;
  if (current==THEME_OK && !strcmp(disk_name,theme_preview_name)) {
    ok=theme_equal(&breeze_theme,&theme_candidate); // no redundant write
    goto done;
  }
  // Both names are reserved for this transaction. Never delete or overwrite
  // an old recovery copy (e.g. following a power failure).
  if (f_stat(THEME_BAK,NULL)!=FR_NO_FILE || f_stat(THEME_TMP,NULL)!=FR_NO_FILE) goto done;
  if (!theme_sd_rewind(NULL)) goto done;
  if (f_open(theme_temp_file,THEME_TMP,FA_CREATE_NEW|FA_WRITE)!=FR_OK) goto done;
  temp_open=temp_owned=true;
  bool copied=breeze_theme_copy_active(theme_sd_read,theme_sd_rewind,NULL,(char *)spi_buffer,
                                       theme_temp_write,theme_temp_file,theme_preview_name);
  FRESULT temp_close=f_close(theme_temp_file); temp_open=false;
  FRESULT source_close=f_close(fs_file); source_open=false;
  if (!copied || temp_close!=FR_OK || source_close!=FR_OK) goto done;
  // Reopen and verify the completed temp file before touching the original.
  if (f_open(fs_file,THEME_TMP,FA_OPEN_EXISTING|FA_READ)!=FR_OK) goto done;
  source_open=true;
  bool valid=breeze_theme_read(theme_sd_read,theme_sd_rewind,NULL,(char *)spi_buffer,
      &theme_candidate,disk_name)==THEME_OK && !strcmp(disk_name,theme_preview_name) &&
      theme_equal(&breeze_theme,&theme_candidate);
  source_close=f_close(fs_file); source_open=false;
  if (!valid || source_close!=FR_OK) goto done;
  if (f_rename(THEME_FILE,THEME_BAK)!=FR_OK) goto done;
  if (f_rename(THEME_TMP,THEME_FILE)!=FR_OK) {
    // If even rollback fails, leave the original intact under themes.bak.
    // The startup loader restores it if themes.ini is missing.
    (void)f_rename(THEME_BAK,THEME_FILE);
    goto done;
  }
  temp_owned=false;
  ok=true;
  (void)f_unlink(THEME_BAK); // if cleanup fails, the backup remains intact
 done:
  if (temp_open && f_close(theme_temp_file)!=FR_OK) ok=false;
  if (source_open && f_close(fs_file)!=FR_OK) ok=false;
  if (temp_owned) (void)f_unlink(THEME_TMP);
  f_mount(NULL,"",0);
  return ok;
}
static void theme_menu_cancel(void) {
  if (!theme_editing) return;
  breeze_theme=theme_saved;
  theme_editing=false;
  menu_invalidate_display();
}
static UI_FUNCTION_ADV_CALLBACK(menu_theme_item_acb) {
  const char *name=data<BREEZE_THEME_PAGE?theme_page.names[data]:"";
  if (b) {
    const char *label=*name?name:(!data&&!theme_page.total?"No themes on SD":"---");
    strcpy(b->label,label); b->icon=BUTTON_ICON_NONE;
    return;
  }
  if (*name && !theme_read_preview(name)) ui_message_box("Theme error","Check themes.ini",1500);
}
static unsigned theme_tile_state(const menuitem_t *m) {
  if (m->reference!=(const void *)menu_theme_item_acb || m->data>=BREEZE_THEME_PAGE) return 0;
  const char *name=theme_page.names[m->data];
  if (!*name) return 0;
  return !strcmp(name,theme_preview_name)?2:1;
}
enum {THEME_PREV,THEME_NEXT,THEME_BACK,THEME_APPLY};
static UI_FUNCTION_CALLBACK(menu_theme_action_cb) {
  switch(data) {
    case THEME_PREV:
    case THEME_NEXT: {
      unsigned page=theme_page_index;
      if (data==THEME_PREV) {if (!page) return; --page;}
      else {if ((page+1u)*BREEZE_THEME_PAGE>=theme_page.total) return; ++page;}
      if (!theme_read_page(page)) ui_message_box("Theme error","Check SD card",1500);
      menu_invalidate_display();
      break;
    }
    case THEME_BACK:
      theme_menu_cancel(); menu_move_back(false); break;
    case THEME_APPLY:
      if (theme_equal(&theme_saved,&breeze_theme) && !strcmp(theme_active_name,theme_preview_name)) {
        // No changes: do not touch the SD, including when it is absent.
        theme_editing=false; menu_move_back(false); break;
      }
      if (!theme_disk_save_active()) {
        ui_message_box("Theme save failed","Check SD / backup",2000); break;
      }
      strcpy(theme_active_name,theme_preview_name);
      theme_editing=false;
      menu_move_back(false); menu_invalidate_display(); break;
  }
}
static const menuitem_t menu_theme[9]={
  {MT_ADV_CALLBACK,0,"Theme",menu_theme_item_acb},
  {MT_ADV_CALLBACK,1,"Theme",menu_theme_item_acb},
  {MT_ADV_CALLBACK,2,"Theme",menu_theme_item_acb},
  {MT_ADV_CALLBACK,3,"Theme",menu_theme_item_acb},
  {MT_CALLBACK,THEME_PREV,"Previous",menu_theme_action_cb},
  {MT_CALLBACK,THEME_NEXT,"Next page",menu_theme_action_cb},
  {MT_CALLBACK,THEME_BACK,"Back",menu_theme_action_cb},
  {MT_CALLBACK,THEME_APPLY,"Apply",menu_theme_action_cb},
  {MT_NEXT,0,NULL,NULL}
};
static UI_FUNCTION_CALLBACK(menu_theme_open_cb) {
  (void)data;
  if (profi_active || theme_editing) return;
  theme_saved=breeze_theme;
  strcpy(theme_preview_name,theme_active_name);
  theme_editing=true; theme_page_index=0;
  (void)theme_read_page(0);
  menu_push_submenu(menu_theme);
  menu_invalidate_display();
}
