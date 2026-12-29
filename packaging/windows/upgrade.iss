var
  Root, NewManifest: String;
  Incoming, Previous: TArrayOfString;
  Backups, Obsolete: TStringList;
  Installing, PostInstall, Verified, Finished: Boolean;

function Attributes(Name: String): Cardinal;
  external 'GetFileAttributesW@kernel32.dll stdcall';
function OpenExisting(Name: String; Access, Share, Security, Disposition, Flags, Template: Cardinal): Integer;
  external 'CreateFileW@kernel32.dll stdcall';
function CloseFileHandle(Handle: Integer): Boolean;
  external 'CloseHandle@kernel32.dll stdcall';
function ReplaceFileName(Source, Destination: String; Flags: Cardinal): Boolean;
  external 'MoveFileExW@kernel32.dll stdcall';

function DefaultFolder(Param: String): String;
begin
  if IsAdminInstallMode then
    Result := ExpandConstant('{commonpf}\{#Product}')
  else
    Result := ExpandConstant('{autodesktop}\{#Product} Portable');
end;

function NoLinks(Path: String): Boolean;
var
  Attr: Cardinal;
  Parent: String;
begin
  Result := False;
  repeat
    Attr := Attributes(Path);
    if (Attr <> $FFFFFFFF) and ((Attr and $400) <> 0) then Exit;
    Parent := ExtractFileDir(Path);
    if Parent = Path then Break;
    Path := Parent;
  until Path = '';
  Result := True;
end;

function ManagedPath(Name: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  if (Name = '') or (Name[1] = '\') or (Pos('..', Name) > 0) or
     (Pos('.\', Name) > 0) or (Pos(' \', Name) > 0) or (Pos('\\', Name) > 0) or
     (Pos('~', Name) > 0) or (Trim(Name) <> Name) or (Name[Length(Name)] = '.') then Exit;
  for I := 1 to Length(Name) do
    if (Ord(Name[I]) < 32) or (Pos(Name[I], '/:*?"<>|') > 0) then Exit;
  Result := (Name = '{#AppExe}') or (Name = 'qt.conf') or
            (CompareText(ExtractFileExt(Name), '.dll') = 0) or
            (Pos('{#ResourceRoot}\', Name) = 1);
end;

function ReadManifest(Path: String; var Lines: TArrayOfString): Boolean;
var
  I: Integer;
  Size: Int64;
  Body: String;
begin
  Result := False;
  if not FileSize64(Path, Size) or (Size > 4194304) then Exit;
  if not LoadStringsFromFile(Path, Lines) or (GetArrayLength(Lines) < 2) then Exit;
  Body := '';
  for I := 1 to GetArrayLength(Lines) - 1 do begin
    if (Copy(Lines[I], 65, 1) <> ' ') or
       not ManagedPath(Copy(Lines[I], 66, 32767)) then Exit;
    Body := Body + Lines[I] + #10;
  end;
  Result := CompareText(Lines[0], 'NQR1 ' + GetSHA256OfUnicodeString(Body)) = 0;
end;

function Available(Path: String): Boolean;
var
  Handle: Integer;
begin
  Result := NoLinks(Path) and not DirExists(Path);
  if not Result or not FileExists(Path) then Exit;
  { A mapped executable can permit DELETE but deny FILE_WRITE_DATA.
    Request both without truncating the file or excluding other readers. }
  Handle := OpenExisting(Path, $10002, 7, 0, 3, 0, 0);
  Result := Handle <> -1;
  if Result then CloseFileHandle(Handle);
end;

function InitializeUninstall: Boolean;
var
  Path: String;
begin
  Path := ExpandConstant('{app}\{#AppExe}');
  Result := False;
  while not Available(Path) do begin
    Log('Cannot remove the installed executable: ' + Path);
    if UninstallSilent then Exit;
    if SuppressibleMsgBox(
      'Close {#Product}, including its tray icon, then click Retry.' + #13#10 +
      'If it is already closed, check write access to ' + Path,
      mbError, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then Exit;
  end;
  Result := True;
end;

procedure Warn(MessageText: String);
begin
  Log(MessageText);
  SuppressibleMsgBox(MessageText, mbInformation, MB_OK, IDOK);
end;

function PlanCleanup(Current: TStringList): String;
var
  I: Integer;
  Name, Path, Ledger: String;
begin
  Result := '';
  Ledger := Root + 'install.manifest';
  if not FileExists(Ledger) or not ReadManifest(Ledger, Previous) then begin
    if FileExists(Ledger) or FileExists(Root + '{#AppExe}') then
      Warn('Missing or invalid file list. Setup will leave obsolete files in place.');
    Exit;
  end;
  for I := 1 to GetArrayLength(Previous) - 1 do begin
    Name := Copy(Previous[I], 66, 32767);
    if Current.IndexOf(Name) >= 0 then Continue;
    Path := Root + Name;
    if not NoLinks(Path) then begin
      Result := 'Cannot clean up a linked path: ' + Path;
      Exit;
    end;
    if not FileExists(Path) then Continue;
    if not Available(Path) then begin
      Result := 'Close {#Product} and unlock ' + Path + ' before continuing.';
      Exit;
    end;
    if CompareText(GetSHA256OfFile(Path), Copy(Previous[I], 1, 64)) = 0 then
      Obsolete.Add(Previous[I])
    else
      Warn('Keeping a modified file that is no longer supplied: ' + Path);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  I: Integer;
  Name, Path: String;
  Current: TStringList;
  Portable: Boolean;
begin
  Root := AddBackslash(ExpandConstant('{app}'));
  Portable := FileExists(Root + '{#Marker}');
  Result := 'Choose a dedicated folder without symbolic links or junctions.';
  if (Root = ExtractFileDrive(Root) + '\') or not NoLinks(RemoveBackslashUnlessRoot(Root)) or
     not Available(Root + 'install.manifest') or not Available(Root + 'install.manifest.new') or
     not Available(Root + '{#Marker}') then Exit;
  Result := 'This folder uses another installation mode. Choose a different folder to keep your profile separate.';
  if IsAdminInstallMode then begin
    if Portable or FileExists(Root + '{#Database}') or FileExists(Root + '{#Product}.ini') then Exit;
  end else if FileExists(Root + 'unins000.dat') or
      (not Portable and (FileExists(Root + '{#AppExe}') or FileExists(Root + 'install.manifest'))) then Exit;

  if NewManifest = '' then begin
    ExtractTemporaryFile('install.manifest');
    NewManifest := ExpandConstant('{tmp}\install.manifest');
    Backups := TStringList.Create;
    Obsolete := TStringList.Create;
  end;
  Result := 'Invalid installation package.';
  if not ReadManifest(NewManifest, Incoming) then Exit;
  Backups.Clear;
  Obsolete.Clear;
  Current := TStringList.Create;
  try
    for I := 1 to GetArrayLength(Incoming) - 1 do begin
      Name := Copy(Incoming[I], 66, 32767);
      Path := Root + Name;
      Result := 'Close {#Product}, including its tray icon, and check write access to ' + Path;
      if not Available(Path) then Exit;
      Current.Add(Name);
      if FileExists(Path) then begin
        Result := 'Could not back up ' + Path;
        if not ForceDirectories(ExtractFileDir(ExpandConstant('{tmp}\previous\') + Name)) or
           not FileCopy(Path, ExpandConstant('{tmp}\previous\') + Name, False) then Exit;
        Backups.Add(Name);
      end;
    end;
    Result := PlanCleanup(Current);
  finally
    Current.Free;
  end;
end;

procedure FinishUpgrade;
var
  I: Integer;
  Path, Staged: String;
begin
  if (not IsAdminInstallMode) and not FileExists(Root + '{#Marker}') then
    RaiseException('The portable marker is missing. Run Setup again.');
  for I := 1 to GetArrayLength(Incoming) - 1 do begin
    Path := Root + Copy(Incoming[I], 66, 32767);
    if not FileExists(Path) or (CompareText(GetSHA256OfFile(Path), Copy(Incoming[I], 1, 64)) <> 0) then
      RaiseException('Incomplete installation. Run Setup again to repair ' + Path);
  end;
  { From here on cleanup may remove old dependencies. Keep the verified
    payload even if cleanup or manifest publication needs a retry. }
  Verified := True;
  { Leave the old manifest in place until cleanup succeeds. A rerun can
    resume after interruption, including files that have already gone. }
  Staged := Root + 'install.manifest.new';
  if not Available(Staged) or not FileCopy(NewManifest, Staged, False) then
    RaiseException('Cannot stage the new file list.');
  for I := 0 to Obsolete.Count - 1 do begin
    Path := Root + Copy(Obsolete[I], 66, 32767);
    if not NoLinks(Path) or (CompareText(GetSHA256OfFile(Path), Copy(Obsolete[I], 1, 64)) <> 0)
       or not DeleteFile(Path) then
      RaiseException('Could not remove ' + Path + '. Run Setup again.');
    Path := ExtractFileDir(Path);
    while (Length(Path) >= Length(Root)) and RemoveDir(Path) do
      Path := ExtractFileDir(Path);
  end;
  if not ReplaceFileName(Staged, Root + 'install.manifest', 9) then
    RaiseException('Could not publish the new file list. Run Setup again.');
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then Installing := True;
  if CurStep = ssPostInstall then begin
    PostInstall := True;
    try
      FinishUpgrade;
      Finished := True;
    except
      Log(GetExceptionMessage);
      SuppressibleMsgBox(GetExceptionMessage, mbError, MB_OK, IDOK);
    end;
  end;
end;

procedure DeinitializeSetup;
var
  I: Integer;
  Name, Path: String;
begin
  { Inno rolls back cancellations but has already committed by ssPostInstall.
    Restore overwritten files in either case. }
  if not Installing or Verified then Exit;
  for I := 0 to Backups.Count - 1 do
    if not NoLinks(Root + Backups[I]) or
       not FileCopy(ExpandConstant('{tmp}\previous\') + Backups[I], Root + Backups[I], False) then
      Log('Failed to restore ' + Backups[I]);
  { Remove only newly introduced files that still match this package. }
  if not PostInstall or (Backups.IndexOf('{#AppExe}') < 0) then Exit;
  for I := 1 to GetArrayLength(Incoming) - 1 do begin
    Name := Copy(Incoming[I], 66, 32767);
    Path := Root + Name;
    if (Backups.IndexOf(Name) < 0) and NoLinks(Path) and FileExists(Path) and
       (CompareText(GetSHA256OfFile(Path), Copy(Incoming[I], 1, 64)) = 0) and
       not DeleteFile(Path) then Log('Failed to remove ' + Path);
  end;
end;

function GetCustomSetupExitCode: Integer;
begin
  { Inno calls this only when it would otherwise report success. }
  if Finished then Result := 0 else Result := 10;
end;
