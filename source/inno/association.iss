{ A private per-user project ProgID. Never rewrite DAZ 3D's ProgID or
  Windows UserChoice. Isolated test builds use a private HKCU subtree. }
function AssociationBase: String;
begin
  #ifdef TestMode
  Result := 'Software\DazStudio6Chinese\InstallerTests\Classes\';
  #else
  Result := 'Software\Classes\';
  #endif
end;

function AssociationId: String;
begin
  Result := 'DazStudio6Chinese.Project';
end;

function AssociationCommand: String;
begin
  Result := '"' + InstallRoot + '\DazStudio6ChineseLauncher.exe" "%1"';
end;

function AssociationIcon: String;
begin
  Result := '"' + InstallRoot + '\dazstudio6.ico",0';
end;

procedure RestoreFileAssociation;
var
  Base, Current, Previous, Command: String;
begin
  if GetIniString('FileAssociation', 'Managed', '', StateFile) <> '1' then Exit;
  Base := AssociationBase;
  if RegQueryStringValue(HKCU, Base + '.duf', '', Current) and
     (Current = AssociationId) then begin
    Previous := GetIniString('FileAssociation', 'Previous', '', StateFile);
    if GetIniString('FileAssociation', 'HadDefault', '0', StateFile) = '1' then begin
      if not RegWriteStringValue(HKCU, Base + '.duf', '', Previous) then
        RaiseException('无法恢复 .duf 原有文件关联。');
    end else begin
      if not RegDeleteValue(HKCU, Base + '.duf', '') then
        RaiseException('无法移除 .duf 中文启动关联。');
      RegDeleteKeyIfEmpty(HKCU, Base + '.duf');
    end;
  end;
  { Preserve another program's later change to our command. }
  if RegQueryStringValue(HKCU, Base + AssociationId + '\shell\open\command', '', Command) and
     (Command = AssociationCommand) then
    if not RegDeleteKeyIncludingSubkeys(HKCU, Base + AssociationId) then
      RaiseException('无法清理中文启动器的文件类型记录。');
  DeleteIniSection('FileAssociation', StateFile);
end;

procedure InstallFileAssociation;
var
  Base, Current, HadDefault: String;
begin
  if not WizardIsTaskSelected('fileassoc') then begin
    RestoreFileAssociation;
    Exit;
  end;
  Base := AssociationBase;
  Current := '';
  HadDefault := '0';
  if RegValueExists(HKCU, Base + '.duf', '') then begin
    if not RegQueryStringValue(HKCU, Base + '.duf', '', Current) then
      RaiseException('.duf 关联格式异常，未修改原设置。');
    HadDefault := '1';
  end;
  { Keep the original backup across upgrades. }
  if (GetIniString('FileAssociation', 'Managed', '', StateFile) <> '1') or
     (Current <> AssociationId) then begin
    if not SetIniString('FileAssociation', 'Previous', Current, StateFile) or
       not SetIniString('FileAssociation', 'HadDefault', HadDefault, StateFile) or
       not SetIniString('FileAssociation', 'Managed', '1', StateFile) then
      RaiseException('无法备份原文件关联，未修改原设置。');
  end;
  try
    if not RegWriteStringValue(HKCU, Base + AssociationId, '', 'DAZ Studio 工程') or
       not RegWriteStringValue(HKCU, Base + AssociationId + '\DefaultIcon', '', AssociationIcon) or
       not RegWriteStringValue(HKCU, Base + AssociationId + '\shell\open\command', '', AssociationCommand) or
       not RegWriteStringValue(HKCU, Base + '.duf', '', AssociationId) then
      RaiseException('无法注册 .duf 中文启动关联。');
  except
    RestoreFileAssociation;
    RaiseException('文件关联设置失败，已尝试恢复原设置；请查看安装日志。');
  end;
end;
