import unreal, json
reg = unreal.AssetRegistryHelpers.get_asset_registry()
out = []
for a in reg.get_assets_by_path('/Game/Data', recursive=True):
    p = str(a.package_name)
    o = unreal.EditorAssetLibrary.load_asset(p)
    if isinstance(o, unreal.DataTable):
        rs = o.get_editor_property('row_struct')
        names = unreal.DataTableFunctionLibrary.get_data_table_row_names(o)
        out.append({'t': p, 'struct': rs.get_name() if rs else None, 'rows': len(names)})
bad = [x for x in out if not x['struct'] or x['rows'] == 0]
open('D:/Data/DeathlessLandsR/Docs/table_check.json', 'w').write(json.dumps({'tables': len(out), 'bad': bad, 'all': out}, indent=1))
unreal.log('DLTABLES DONE tables=%d bad=%d' % (len(out), len(bad)))
